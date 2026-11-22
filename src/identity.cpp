#include "identity.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QPair>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimeZone>
#include <QUrl>
#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include "accountrecord.h"
#include "accounts.h"
#include "backend.h"
#include "controlcommands.h"
#include "fixcommand.h"
#include "fixstate.h"
#include "machineguard.h"
#include "syncconfig.h"

namespace {

// rclone's default log format on stderr: the date and time (microseconds
// only when asked for), then the level padded to six characters and a
// colon. A line counts only when it starts so, never when the text sits
// after something else, as it could inside a file name in the Drive.
constexpr char kLogPrefix[] = R"(^(?:\d{4}/\d{2}/\d{2} \d{2}:\d{2}:\d{2}(?:\.\d+)? )?)";

// The line rclone's drive backend logs at -vv once Drive's files/root
// answered (rclone 1.75.2, checked on 2026-11-21; the format string is
// pinned by rcloneBinaryHoldsTheRootIdLine).
const QRegularExpression &rootIdPattern() {
    static const QRegularExpression pattern(
        QString(kLogPrefix)
        + R"(DEBUG : Google drive root '': 'root_folder_id = ([A-Za-z0-9_-]{8,128})' - save this in the config to speed up startup$)");
    return pattern;
}

// A CRITICAL or ERROR line, its text after the level.
const QRegularExpression &failurePattern() {
    static const QRegularExpression pattern(QString(kLogPrefix) + R"((?:CRITICAL|ERROR ): (.+)$)");
    return pattern;
}

constexpr int kFailureCharacters = 200;

// Variables that would send rclone's log somewhere other than its stderr,
// change its format, or make it dump requests (which print the bearer
// token): the read takes them out of the environment it otherwise inherits.
// rclone 1.75.2 logs to the journal, and nothing to stderr, when
// JOURNAL_STREAM names its own stderr (tried 2026-11-21); the fresh pipe a
// QProcess gives it never does, but without the variable the -vv lines can
// never reach the journal, whatever the parent was started by.
constexpr const char *kDroppedVariables[] = {"RCLONE_DUMP",      "RCLONE_LOG_FILE",     "RCLONE_LOG_FORMAT",
                                             "RCLONE_LOG_LEVEL", "RCLONE_USE_JSON_LOG", "RCLONE_SYSLOG",
                                             "RCLONE_LOG_SYSTEMD", "JOURNAL_STREAM"};

QStringList stderrLines(const QByteArray &bytes) {
    QStringList lines;
    for (QByteArray line : bytes.split('\n')) {
        if (line.endsWith('\r'))
            line.chop(1);
        lines << QString::fromUtf8(line);
    }
    return lines;
}

}  // namespace

// A value that is anything but an empty string counts as set, so an odd one
// fails closed.
QString identityUnsupportedReason(const QJsonObject &sections, const QString &name) {
    if (!sections.value(name).isObject())
        return QString("rclone has no remote called %1").arg(name);
    const QJsonObject section = sections.value(name).toObject();
    if (section.value("type").toString() != "drive")
        return QString("the remote %1 is not Google Drive").arg(name);
    const auto set = [&section](const char *key) {
        const QJsonValue value = section.value(key);
        return !value.isUndefined() && !(value.isString() && value.toString().isEmpty());
    };
    if (set("root_folder_id"))
        return QString("the remote %1 sets root_folder_id, so DriveSync cannot tell which Google account it syncs with")
            .arg(name);
    if (set("team_drive"))
        return QString("the remote %1 is a shared drive (team_drive), so DriveSync cannot tell which Google account "
                       "it syncs with")
            .arg(name);
    return QString();
}

namespace {

using Secrets = QList<QPair<QString, QString>>;  // a value, what replaces it

// What rclone may have been given for this remote: the client named and,
// from the section already in memory, the section's own client (a
// taken-over remote's is not the shipped one) and its tokens. Longest
// first, so no value is half replaced through a shorter one inside it.
Secrets secretsOf(const std::optional<OAuthClient> &client, const QJsonObject &section) {
    Secrets secrets;
    if (client)
        secrets << qMakePair(client->id, QString("<client id>")) << qMakePair(client->secret, QString("<client secret>"));
    secrets << qMakePair(section.value("client_id").toString(), QString("<client id>"))
            << qMakePair(section.value("client_secret").toString(), QString("<client secret>"));
    const QJsonObject token = QJsonDocument::fromJson(section.value("token").toString().toUtf8()).object();
    secrets << qMakePair(token.value("access_token").toString(), QString("<token>"))
            << qMakePair(token.value("refresh_token").toString(), QString("<token>"));
    std::stable_sort(secrets.begin(), secrets.end(),
                     [](const auto &a, const auto &b) { return a.first.size() > b.first.size(); });
    return secrets;
}

// An address rclone quotes ("https://www.googleapis.com/drive/v3/files/root?...")
// or writes bare: its host in angle brackets, or <url> when it names none
// that looks like one. The host says which request failed; the path and the
// query are what pushed the cause past the cut.
QString shortAddress(const QString &address) {
    static const QRegularExpression host(QRegularExpression::anchoredPattern(R"([A-Za-z0-9.:-]{1,253})"));
    const QString name = QUrl(address).host();
    return host.match(name).hasMatch() ? "<" + name + ">" : QString("<url>");
}

QString withShortAddresses(QString text) {
    static const QRegularExpression quoted(R"re("(https?://[^"]*)")re", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression bare(R"(https?://[^\s"]+)", QRegularExpression::CaseInsensitiveOption);
    for (const QRegularExpression *pattern : {&quoted, &bare}) {
        QString out;
        qsizetype from = 0;
        for (auto it = pattern->globalMatch(text); it.hasNext();) {
            const QRegularExpressionMatch match = it.next();
            out += text.mid(from, match.capturedStart(0) - from);
            out += shortAddress(match.captured(pattern == &quoted ? 1 : 0));
            from = match.capturedEnd(0);
        }
        text = out + text.mid(from);
    }
    return text;
}

// rclone's advice to run "rclone config reconnect" needs a terminal, and
// DriveSync offers its own sign-in instead, so it is never repeated: the
// shapes rclone 1.75.2's binary holds go whole with the separator before
// them, and any other part of the wrapped error that names the command goes
// too.
QString withoutReconnectAdvice(QString text) {
    static const QRegularExpression shapes[] = {
        QRegularExpression(R"((?:\s*[:-]\s*)?maybe token expired\? - try refreshing with "rclone config reconnect [^"]*")",
                           QRegularExpression::CaseInsensitiveOption),
        QRegularExpression(R"(\s*-?\s*please run:? rclone config reconnect(?: [^\s:]*:)?)",
                           QRegularExpression::CaseInsensitiveOption),
        QRegularExpression(R"(\s*-?\s*(?:try re-running|run) `rclone config reconnect`)",
                           QRegularExpression::CaseInsensitiveOption)};
    const QString before = text;
    for (const QRegularExpression &shape : shapes)
        text.remove(shape);
    if (text.contains("rclone config reconnect", Qt::CaseInsensitive)) {
        QStringList parts = text.split(": ");
        parts.removeIf([](const QString &part) { return part.contains("rclone config reconnect", Qt::CaseInsensitive); });
        text = parts.join(": ");
    }
    if (text == before)
        return text;
    static const QRegularExpression edges(R"(^[\s:-]+|[\s:-]+$)");
    return text.remove(edges);
}

// "rclone failed: " and rclone's last CRITICAL or ERROR line, its date and
// level left out, every secret replaced first (shortening or cutting before
// could leave half a secret the replacement no longer finds), control
// characters made spaces (the text reaches cards, the window and the bar),
// the addresses shortened, rclone's reconnect advice dropped, then cut to
// its end: rclone wraps each error around the one below it, so the cause
// ("connect: connection refused") comes last.
QString failureText(const QByteArray &stderrBytes, int exitCode, bool crashed, const Secrets &secrets) {
    QString last;
    for (const QString &line : stderrLines(stderrBytes)) {
        const QRegularExpressionMatch match = failurePattern().match(line);
        if (match.hasMatch())
            last = match.captured(1);
    }
    if (last.isEmpty())
        return crashed ? QString("rclone stopped before it finished")
                       : QString("rclone failed with exit code %1").arg(exitCode);
    for (const auto &[value, replacement] : secrets) {
        if (!value.isEmpty())  // an empty needle would insert the replacement everywhere
            last.replace(value, replacement);
    }
    for (QChar &character : last) {
        if (character.unicode() < 0x20 || character.unicode() == 0x7f)
            character = QLatin1Char(' ');
    }
    last = withoutReconnectAdvice(withShortAddresses(last));
    if (last.size() > kFailureCharacters)
        last = "..." + last.right(kFailureCharacters - 3);
    return "rclone failed: " + last;
}

}  // namespace

QString scrubbedOfSecrets(QString text, const std::optional<OAuthClient> &client, const QJsonObject &section) {
    for (const auto &[value, replacement] : secretsOf(client, section)) {
        if (!value.isEmpty())
            text.replace(value, replacement);
    }
    return text;
}

QString parseRootFolderId(const QByteArray &stderrBytes) {
    QString found;
    for (const QString &line : stderrLines(stderrBytes)) {
        const QRegularExpressionMatch match = rootIdPattern().match(line);
        if (!match.hasMatch())
            continue;
        const QString id = match.captured(1);
        if (!found.isEmpty() && found != id)
            return QString();  // two roots: no answer, whichever is right
        found = id;
    }
    return found;
}

RootIdRead readDriveRootId(const IdentityTools &tools, const QString &remoteName, const QStringList &configFlags) {
    RootIdRead read;
    QJsonObject sections;
    if (const QString error = dumpRcloneSections(tools.rclone, configFlags, tools.dumpTimeoutMs, &sections);
        !error.isEmpty()) {
        read.error = error;
        return read;
    }
    if (const QString reason = identityUnsupportedReason(sections, remoteName); !reason.isEmpty()) {
        read.error = reason;
        read.unsupported = true;
        return read;
    }
    // One low-level retry: offline, rclone's default ten take about 99 s,
    // past the budget, and one ends in about 5 s on rclone's own reason
    // (2026-11-21). The token refresh keeps its own tries inside it.
    const QStringList arguments = QStringList{"-vv",         "lsjson", remoteName + ":", "--max-depth",
                                              "1",           "--dirs-only", "--low-level-retries", "1"}
                                  + configFlags;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    for (const char *name : kDroppedVariables)
        environment.remove(name);
    QProcess process;
    process.setProcessEnvironment(environment);
    process.setStandardInputFile(QProcess::nullDevice());
    // The listing names the user's folders: it never enters memory.
    process.setStandardOutputFile(QProcess::nullDevice());
    process.start(tools.rclone, arguments);
    if (!process.waitForStarted(tools.readTimeoutMs)) {
        read.error = "rclone did not start";
        return read;
    }
    if (!process.waitForFinished(tools.readTimeoutMs) && process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(1000);
        read.error = QString("rclone did not answer within %1 s").arg(tools.readTimeoutMs / 1000.0, 0, 'g', 3);
        return read;
    }
    // In memory only: the -vv lines quote the request, the config file used
    // and, on some failures, more of the section than is ever shown.
    const QByteArray stderrBytes = process.readAllStandardError();
    const bool crashed = process.exitStatus() != QProcess::NormalExit;
    if (crashed || process.exitCode() != 0) {
        // A root id on a failed run is no answer: the listing is also the
        // token's check, which a sign-in relies on.
        read.error = failureText(stderrBytes, process.exitCode(), crashed,
                                 secretsOf(tools.scrub, sections.value(remoteName).toObject()));
        return read;
    }
    read.id = parseRootFolderId(stderrBytes);
    if (read.id.isEmpty())
        read.error = "rclone printed no My Drive root id";
    return read;
}

namespace {

constexpr int kHoldVersion = 1;
constexpr int kIdentityReadVersion = 1;

bool knownHoldCause(const QString &cause) { return cause == "pending" || cause == "otherAccount" || cause == "unchecked"; }

// What a pending hold can have replaced: never another pending one, since
// only one sign-in at a time works on an account.
bool knownPreviousCause(const QString &cause) { return cause == "otherAccount" || cause == "unchecked"; }

QDateTime holdTime(const QJsonValue &value) {
    const qint64 seconds = value.toInteger();
    return seconds > 0 ? QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC) : QDateTime();
}

// The program at pid is "drive-sync signin": argv[0] by its exact base name,
// since "drive-sync" is also a piece of drive-sync.sh and of the units'
// command lines, then the command word. The app's old names never wrote a
// hold, so they never count.
bool signInRunning(const QString &proc, qint64 pid) {
    if (pid <= 0)
        return false;
    QFile cmdline(QString("%1/%2/cmdline").arg(proc).arg(pid));
    if (!cmdline.open(QIODevice::ReadOnly))
        return false;
    const QList<QByteArray> argv = cmdline.readAll().split('\0');
    return QFileInfo(QString::fromLocal8Bit(argv.value(0))).fileName() == "drive-sync" && argv.value(1) == "signin";
}

// A hold file that does not read still holds: syncing a folder with an
// account that may be the wrong one is the worse mistake.
IdentityHold unreadableHold(const QString &file, const QString &why) {
    IdentityHold hold;
    hold.present = true;
    hold.cause = "unchecked";
    hold.reason = QString("%1 cannot be read: %2").arg(file, why);
    return hold;
}

// Why writeIdentityHold refuses hold, or empty: each cause carries exactly
// its own fields, so what is written reads back as it was written.
QString holdRefusal(const IdentityHold &hold) {
    if (!knownHoldCause(hold.cause))
        return QString("an identity hold cannot have the cause \"%1\"").arg(hold.cause);
    if (!hold.since.isValid() || hold.since.toSecsSinceEpoch() <= 0)
        return "an identity hold needs the time it began";
    const bool pending = hold.cause == "pending";
    const bool unchecked = hold.cause == "unchecked";
    if (pending != (hold.pid > 0))
        return pending ? "a pending identity hold needs the pid of its sign-in" : "only a pending identity hold has a pid";
    if (unchecked == hold.reason.isEmpty())
        return unchecked ? "an unchecked identity hold needs its reason" : "only an unchecked identity hold has a reason";
    if (hold.previousCause.isEmpty() && hold.previousReason.isEmpty())
        return QString();
    if (!pending)
        return "only a pending identity hold names the hold it replaced";
    if (!knownPreviousCause(hold.previousCause))
        return QString("a pending identity hold cannot replace the cause \"%1\"").arg(hold.previousCause);
    if ((hold.previousCause == "unchecked") == hold.previousReason.isEmpty())
        return "the hold a pending one replaced has a reason only when it was unchecked";
    return QString();
}

}  // namespace

QString identityHoldPath(const QString &appState) { return appState + "/identity-hold.json"; }

IdentityHold readIdentityHold(const QString &appState, const QString &proc, const QDateTime &now) {
    if (appState.isEmpty())
        return {};
    const QString file = identityHoldPath(appState);
    // A link that leads nowhere is still something in the hold's place.
    const QFileInfo info(file);
    if (!info.exists() && !info.isSymLink())
        return {};
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly))
        return unreadableHold(file, in.errorString());
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(in.readAll(), &parseError);
    if (!document.isObject())
        return unreadableHold(file, document.isNull() ? parseError.errorString() : QString("not a JSON object"));
    const QJsonObject object = document.object();
    if (object.value("version").toInteger() != kHoldVersion)
        return unreadableHold(file, QString("its version is %1, and DriveSync reads version %2")
                                        .arg(object.value("version").toInteger())
                                        .arg(kHoldVersion));
    IdentityHold hold;
    hold.present = true;
    hold.cause = object.value("cause").toString();
    hold.since = holdTime(object.value("since"));
    if (!knownHoldCause(hold.cause))
        return unreadableHold(file, "it names no cause DriveSync knows");
    if (hold.cause == "otherAccount")
        return hold;
    if (hold.cause == "unchecked") {
        hold.reason = object.value("reason").toString();
        return hold.reason.isEmpty() ? unreadableHold(file, "it gives no reason") : hold;
    }

    hold.pid = object.value("pid").toInteger();
    const QJsonValue previous = object.value("previous");
    if (!previous.isUndefined()) {
        hold.previousCause = previous.toObject().value("cause").toString();
        hold.previousReason = previous.toObject().value("reason").toString();
        if (!knownPreviousCause(hold.previousCause)
            || (hold.previousCause == "unchecked") == hold.previousReason.isEmpty())
            return unreadableHold(file, "the hold it replaced does not read");
    }
    // Live only while its sign-in runs and could still be running: a pid
    // reused by a later sign-in must not keep an old hold live, and a since
    // ahead of now (a clock that went back) tells nothing about its age.
    const qint64 age = hold.since.isValid() && now.isValid() ? hold.since.secsTo(now) : -1;
    const bool young = age >= 0 && age <= qint64(kSignInTimeoutMs / 1000 + kPendingHoldGraceSeconds);
    hold.live = young && signInRunning(proc, hold.pid);
    if (!hold.live) {
        // The token may have changed before the sign-in stopped: only a
        // check of the account lifts this, never a reader.
        hold.cause = "unchecked";
        hold.reason = kSignInStoppedReason;
    }
    return hold;
}

bool writeIdentityHold(const QString &appState, const IdentityHold &hold, QString *error) {
    const auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return false;
    };
    if (const QString refusal = holdRefusal(hold); !refusal.isEmpty())
        return fail(refusal);
    if (appState.isEmpty())
        return fail("an identity hold needs the account's state folder");
    QJsonObject object{{"version", kHoldVersion}, {"cause", hold.cause}, {"since", hold.since.toSecsSinceEpoch()}};
    if (hold.cause == "pending") {
        object.insert("pid", hold.pid);
        if (!hold.previousCause.isEmpty())
            object.insert("previous", QJsonObject{{"cause", hold.previousCause}, {"reason", hold.previousReason}});
    } else if (hold.cause == "unchecked") {
        object.insert("reason", hold.reason);
    }
    const QString file = identityHoldPath(appState);
    if (!QDir().mkpath(appState))
        return fail(QString("cannot write %1").arg(file));
    QSaveFile out(file);
    if (!out.open(QIODevice::WriteOnly))
        return fail(QString("cannot write %1: %2").arg(file, out.errorString()));
    out.write(QJsonDocument(object).toJson(QJsonDocument::Compact));
    if (!out.commit())
        return fail(QString("cannot write %1: %2").arg(file, out.errorString()));
    return true;
}

bool clearIdentityHold(const QString &appState) {
    if (appState.isEmpty())
        return true;
    const QFileInfo info(identityHoldPath(appState));
    return (!info.exists() && !info.isSymLink()) || QFile::remove(info.filePath());
}

QString identityHoldRefusal(const BackendPaths &paths, const QDateTime &now) {
    const IdentityHold hold = readIdentityHold(paths.appState, paths.proc, now);
    if (!hold.present)
        return QString();
    // The sign-in that wrote it resolves it within minutes; what holds the
    // account is that its token may be changing under the command.
    if (hold.live)
        return "a sign-in is under way";
    if (hold.cause == "otherAccount")
        return "DriveSync holds this account: the last sign-in returned another Google account; sign in again with "
               "the right one";
    // Anything else that is not live holds as unchecked, as summarize shows it.
    return "DriveSync holds this account: it could not check which Google account the sign-in returned: " + hold.reason;
}


IdentityLock::IdentityLock(const QString &appState, int waitMs) {
    if (appState.isEmpty() || !QDir().mkpath(appState))
        return;
    // O_CLOEXEC: rclone runs while this is held, and a descriptor it
    // inherited would keep the flock after systemd stopped this command.
    m_fd = ::open(QFile::encodeName(appState + "/identity.lock").constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (m_fd < 0)
        return;
    // flock has no time limit of its own: tries a little apart until waitMs
    // has gone by, which is never for the callers that skip.
    QElapsedTimer clock;
    clock.start();
    while (::flock(m_fd, LOCK_EX | LOCK_NB) != 0) {
        if ((errno != EWOULDBLOCK && errno != EINTR) || clock.elapsed() >= waitMs) {
            ::close(m_fd);
            m_fd = -1;
            return;
        }
        ::usleep(50 * 1000);
    }
}

IdentityLock::~IdentityLock() {
    if (m_fd >= 0)
        ::close(m_fd);  // closing the descriptor releases the flock
}

QString identityReadPath(const QString &appState) { return appState + "/identity-read.json"; }

std::optional<IdentityReadAttempt> readIdentityAttempt(const QString &appState) {
    if (appState.isEmpty())
        return std::nullopt;
    QFile in(identityReadPath(appState));
    if (!in.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QJsonObject object = QJsonDocument::fromJson(in.readAll()).object();
    IdentityReadAttempt attempt;
    attempt.tried = holdTime(object.value("tried"));
    attempt.error = object.value("error").toString();
    if (object.value("version").toInteger() != kIdentityReadVersion || !attempt.tried.isValid())
        return std::nullopt;
    return attempt;
}

namespace {

// Something else may be working on the account or its token: a fix, an
// identity hold (a live sign-in's included), the move to accounts or a
// takeover. The first read then waits for a later run.
bool readMustWait(const BackendPaths &paths, const QDateTime &now) {
    return moveInProgress(paths.globalState()) || takeoverLockHeld(paths.globalState(), paths.proc)
           || fixPresent(paths.appState) || readIdentityHold(paths.appState, paths.proc, now).present;
}

bool rootIdStored(const QString &recordPath) {
    const auto record = readAccountRecord(recordPath, nullptr);
    return record && !record->driveRootId.isEmpty();
}

// The last try is an hour old or more, or tells nothing: a try ahead of now
// (a clock that went back) or one that does not read.
bool readDue(const QString &appState, const QDateTime &now) {
    const auto attempt = readIdentityAttempt(appState);
    if (!attempt)
        return true;
    const qint64 age = attempt->tried.secsTo(now);
    return age < 0 || age >= kIdentityReadRetrySeconds;
}

bool writeAttempt(const QString &appState, const QDateTime &now, const QString &error) {
    if (!QDir().mkpath(appState))
        return false;
    QSaveFile out(identityReadPath(appState));
    if (!out.open(QIODevice::WriteOnly))
        return false;
    const QJsonObject object{{"version", kIdentityReadVersion}, {"tried", now.toSecsSinceEpoch()}, {"error", error}};
    out.write(QJsonDocument(object).toJson(QJsonDocument::Compact));
    return out.commit();
}

// What the read ended in, written under the account's lock: the id into the
// record's empty field (the try then goes), or the try with its error. A
// hold written meanwhile wins: nothing is stored over it. Nothing at all
// while the move runs or when the account's paths moved.
void settleRead(const BackendPaths &paths, const QDateTime &now, const QString &id, QString error) {
    const AccountWriteLock lock(paths);
    if (!lock.refusal().isEmpty() || lock.stale() || readIdentityHold(paths.appState, paths.proc, now).present)
        return;
    if (!id.isEmpty()) {
        auto record = readAccountRecord(paths.accountRecord, &error);
        if (record) {
            // Another writer may have stored one meanwhile: it is kept.
            if (record->driveRootId.isEmpty()) {
                record->driveRootId = id;
                if (!writeAccountRecord(paths.accountRecord, *record, &error)) {
                    writeAttempt(paths.appState, now, error);
                    return;
                }
            }
            QFile::remove(identityReadPath(paths.appState));
            return;
        }
    }
    writeAttempt(paths.appState, now, error);
}

}  // namespace

void identityAfterRun(const BackendPaths &paths, const RecordTools &record, const IdentityTools &tools,
                      const QDateTime &now) {
    // Legacy mode, the view with no account and paths built by hand write
    // nothing of this step: an accounts/ folder made on a legacy machine
    // would flip the resolver to accounts mode with no account.
    if (!paths.accountsMode || paths.accountRecord.isEmpty() || paths.appState.isEmpty())
        return;
    if (readMustWait(paths, now) || rootIdStored(paths.accountRecord) || !readDue(paths.appState, now))
        return;
    const IdentityLock identityLock(paths.appState);
    if (!identityLock.held())
        return;  // a sign-in or a retry works on the account and reads the id itself
    // What ran before this took the lock may have stored the id or left a hold.
    if (readMustWait(paths, now) || rootIdStored(paths.accountRecord))
        return;
    if (const QString error = ensureAccountRecord(paths, record); !error.isEmpty())
        return settleRead(paths, now, QString(), error);
    QString error;
    const auto stored = readAccountRecord(paths.accountRecord, &error);
    const auto config = loadSyncConfig(paths.config, &error);
    if (!stored || !config)
        return settleRead(paths, now, QString(), error);
    // The id is stored for the remote the record names, read through the
    // remote the runs use: when the two differ (a record edited by hand),
    // neither can vouch for the other.
    const QString remote = config->remote.section(':', 0, 0);
    const QString file = rcloneConfigFile(config->rcloneFlags);
    if (stored->remote != remote || stored->rcloneConfig != file)
        return settleRead(paths, now, QString(), "the account record names another remote than the account's config");
    // Only the --config pair: the config's other flags are bisync's.
    const RootIdRead read =
        readDriveRootId(tools, remote, file.isEmpty() ? QStringList() : QStringList{"--config", file});
    settleRead(paths, now, read.id, read.error);
}

IdentityStatus identityStatus(const BackendPaths &paths) {
    IdentityStatus status{"missing", QString(), QDateTime()};
    // Legacy mode reads nothing, so it has nothing to show either.
    if (!paths.accountsMode || paths.accountRecord.isEmpty())
        return status;
    if (rootIdStored(paths.accountRecord)) {
        status.identity = "stored";
        return status;
    }
    if (const auto attempt = readIdentityAttempt(paths.appState)) {
        status.error = attempt->error;
        status.tried = attempt->tried;
    }
    return status;
}

QString identityLine(const BackendPaths &account) {
    const IdentityStatus identity = identityStatus(account);
    if (identity.identity == "stored")
        return "identity stored";
    if (identity.tried.isValid())
        return QString("identity not stored yet (%1, tried %2)")
            .arg(identity.error, identity.tried.toLocalTime().toString("yyyy/MM/dd HH:mm"));
    return "identity not read yet";
}

namespace {

constexpr char kRetryLiveSignIn[] = "a sign-in of this account is under way";
constexpr char kRetryLocked[] = "another check of this account is under way";
constexpr char kRetryBusy[] = "a run of this account is under way";
constexpr char kRetryHoldChanged[] = "the hold changed while DriveSync checked the account";
constexpr char kRetryLegacy[] = "DriveSync keeps no identity before the move to accounts";
constexpr char kRetryMoving[] = "DriveSync is moving to accounts; try again in a minute";
constexpr char kRetryPathsMoved[] = "the account's folders moved while DriveSync waited for them; try again";

IdentityOutcome skippedBecause(const QString &reason) { return {"skipped", reason}; }

// No hold: what is stored, with nothing read.
IdentityOutcome storedOutcome(const BackendPaths &paths) { return {identityStatus(paths).identity, QString()}; }

// The hold file as it is: whether something is in its place (a link that
// leads nowhere too) and its bytes. The retry writes only while it is the
// same as under identity.lock.
struct HoldFile {
    bool exists = false;
    QByteArray bytes;
    bool operator==(const HoldFile &other) const { return exists == other.exists && bytes == other.bytes; }
};

HoldFile holdFile(const QString &appState) {
    const QFileInfo info(identityHoldPath(appState));
    HoldFile file;
    file.exists = info.exists() || info.isSymLink();
    QFile in(info.filePath());
    if (file.exists && in.open(QIODevice::ReadOnly))
        file.bytes = in.readAll();
    return file;
}

// Whether the hold file already says cause (with reason, when unchecked):
// a retry that ends where the hold is leaves its bytes alone.
bool holdFileSays(const QByteArray &bytes, const QString &cause, const QString &reason) {
    const QJsonObject object = QJsonDocument::fromJson(bytes).object();
    return object.value("version").toInteger() == kHoldVersion && object.value("cause").toString() == cause
           && (cause != "unchecked" || object.value("reason").toString() == reason);
}

// Why a run of the account, or a step of its fix, may be using the token
// now (unitBusy counts deactivating, notify still at work), or empty. A
// systemd that cannot be asked cannot say that none is.
QString unitsAtWork(const BackendPaths &paths) {
    for (const QString &unit : {paths.serviceUnit, paths.fixUnit}) {
        QString error;
        const QString state = unitState(paths, unit, &error);
        if (!error.isEmpty())
            return QString("cannot tell whether a run of this account is under way: %1").arg(error);
        if (unitBusy(state))
            return kRetryBusy;
    }
    return QString();
}

// The read's answer, under the account's lock, and only while the hold
// file is still what the retry read under identity.lock. As a sign-in again
// settles (Task 7 step 8), with two differences: a read with no answer
// keeps an otherAccount hold as it is, since a failed check tells nothing
// about the token, and a hold that is rewritten keeps the since it had (a
// file that did not read has none, so it gets now).
IdentityOutcome settleRetry(const BackendPaths &paths, const HoldFile &before, const IdentityHold &held,
                            const RootIdRead &read, const QDateTime &now) {
    const AccountWriteLock lock(paths);
    if (!lock.refusal().isEmpty())
        return skippedBecause(lock.refusal());
    if (lock.stale())
        return skippedBecause(kRetryPathsMoved);
    const HoldFile current = holdFile(paths.appState);
    if (!(current == before))
        return skippedBecause(kRetryHoldChanged);
    const auto holdAs = [&](const QString &cause, const QString &reason) -> IdentityOutcome {
        if (holdFileSays(current.bytes, cause, reason))
            return {cause, reason};
        IdentityHold hold;
        hold.cause = cause;
        hold.since = held.since.isValid() ? held.since : now;
        hold.reason = cause == "unchecked" ? reason : QString();
        QString error;
        if (!writeIdentityHold(paths.appState, hold, &error))
            return skippedBecause(error);
        return {cause, reason};
    };
    const auto noAnswer = [&](const QString &reason) -> IdentityOutcome {
        if (held.cause == "otherAccount")
            return {"otherAccount", reason};
        return holdAs("unchecked", reason);
    };
    const auto lift = [&](const QString &result) -> IdentityOutcome {
        if (!clearIdentityHold(paths.appState))
            return skippedBecause(QString("cannot remove %1").arg(identityHoldPath(paths.appState)));
        return {result, QString()};
    };
    if (read.id.isEmpty())
        return noAnswer(read.error.isEmpty() ? QString("rclone printed no My Drive root id") : read.error);
    QString error;
    auto record = readAccountRecord(paths.accountRecord, &error);
    if (!record)
        return noAnswer(error);
    if (record->driveRootId.isEmpty()) {
        record->driveRootId = read.id;
        if (!writeAccountRecord(paths.accountRecord, *record, &error))
            return noAnswer(error);
        return lift("stored");
    }
    if (record->driveRootId != read.id)
        return holdAs("otherAccount", QString());
    return lift("matched");
}

}  // namespace

IdentityOutcome retryIdentity(const BackendPaths &paths, const RecordTools &record, const IdentityTools &tools,
                              const QDateTime &now) {
    // Looked at before the lock, so a live sign-in, no hold, or legacy mode
    // never makes identity.lock.
    const IdentityHold first = readIdentityHold(paths.appState, paths.proc, now);
    if (!first.present)
        return storedOutcome(paths);
    if (first.live)
        return skippedBecause(kRetryLiveSignIn);
    if (!paths.accountsMode || paths.accountRecord.isEmpty())
        return skippedBecause(kRetryLegacy);
    if (moveInProgress(paths.globalState()))
        return skippedBecause(kRetryMoving);
    const IdentityLock identityLock(paths.appState);
    if (!identityLock.held())
        return skippedBecause(kRetryLocked);
    // Again under the lock: a sign-in may have ended in between.
    const HoldFile before = holdFile(paths.appState);
    const IdentityHold held = readIdentityHold(paths.appState, paths.proc, now);
    if (!held.present)
        return storedOutcome(paths);
    if (held.live)
        return skippedBecause(kRetryLiveSignIn);
    // The hold keeps every run and fix step from starting, so one look is
    // enough: what is at work now started before the hold.
    if (const QString why = unitsAtWork(paths); !why.isEmpty())
        return skippedBecause(why);
    QString error;
    const auto config = loadSyncConfig(paths.config, &error);
    if (!config)
        return skippedBecause(error);
    if (const QString recordError = ensureAccountRecord(paths, record); !recordError.isEmpty())
        return skippedBecause(recordError);
    const auto stored = readAccountRecord(paths.accountRecord, &error);
    if (!stored)
        return skippedBecause(error);
    // The id is stored for the record's remote and read through the
    // config's: when they differ, neither vouches for the other.
    const QString remote = config->remote.section(':', 0, 0);
    const QString file = rcloneConfigFile(config->rcloneFlags);
    if (stored->remote != remote || stored->rcloneConfig != file)
        return skippedBecause("the account record names another remote than the account's config");
    // Only the --config pair: the config's other flags are bisync's.
    const RootIdRead read =
        readDriveRootId(tools, remote, file.isEmpty() ? QStringList() : QStringList{"--config", file});
    return settleRetry(paths, before, held, read, now);
}

namespace {

// Why the account is still held after the command, in the command's own
// words (English and untranslated, as the other commands' errors).
QString stillHeldText(const IdentityOutcome &outcome) {
    if (outcome.result == "otherAccount") {
        QString text = "DriveSync still holds this account: its sign-in belongs to another Google account than the one "
                       "this folder syncs with; sign in again with that account";
        if (!outcome.reason.isEmpty())
            text += QString(" (checking it again failed: %1)").arg(outcome.reason);
        return text;
    }
    if (outcome.result == "unchecked")
        return "DriveSync still holds this account: it could not check which Google account its sign-in belongs to: "
               + outcome.reason;
    if (outcome.result == "skipped")
        return "DriveSync still holds this account and did not check it now: " + outcome.reason;
    // Lifted, then held again by a sign-in or a check that came right after.
    return "DriveSync holds this account again: a sign-in or another check changed it meanwhile";
}

// What the command says when the account is not held.
QString notHeldText(const IdentityOutcome &outcome, const BackendPaths &paths) {
    if (outcome.result == "matched")
        return "identity checked: the same Google account, so DriveSync no longer holds this account";
    if (outcome.result == "skipped")
        return "identity not checked: " + outcome.reason;
    return identityLine(paths);
}

int identityAnswer(bool json, const QString &identity, bool held, const QString &error, const QString &line,
                   QTextStream &out, QTextStream &err) {
    if (json) {
        out << QJsonDocument(QJsonObject{{"ok", error.isEmpty()}, {"error", error}, {"identity", identity}, {"held", held}})
                   .toJson(QJsonDocument::Compact)
            << "\n";
        out.flush();
    } else if (!error.isEmpty()) {
        err << "drive-sync: " << error << "\n";
        err.flush();
    } else {
        out << line << "\n";
        out.flush();
    }
    return error.isEmpty() ? 0 : 1;
}

}  // namespace

int runIdentityCommand(const QStringList &arguments, const BackendPaths &paths, const RecordTools &record,
                       const IdentityTools &tools, QTextStream &out, QTextStream &err) {
    QStringList rest = arguments;
    const bool json = rest.removeAll("--json") > 0;
    const auto heldNow = [&paths] {
        return readIdentityHold(paths.appState, paths.proc, QDateTime::currentDateTimeUtc()).present;
    };
    if (!rest.isEmpty())
        return identityAnswer(json, QString(), heldNow(), "usage: drive-sync identity [--json]", QString(), out, err);
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const IdentityHold hold = readIdentityHold(paths.appState, paths.proc, now);
    // A retry reaches the remote, so the machine's guard comes first, as for
    // a sign-in; the watchdog asks it once for the machine instead.
    QString guard;
    if (hold.present && !hold.live && paths.accountsMode && !paths.accountRecord.isEmpty())
        guard = machineGuardRefusal(paths, loadSyncConfig(paths.config, nullptr).value_or(SyncConfig()));
    const IdentityOutcome outcome = guard.isEmpty() ? retryIdentity(paths, record, tools, now) : skippedBecause(guard);
    const bool held = heldNow();
    return identityAnswer(json, outcome.result, held, held ? stillHeldText(outcome) : QString(),
                          held ? QString() : notHeldText(outcome, paths), out, err);
}
