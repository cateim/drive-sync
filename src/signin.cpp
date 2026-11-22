#include "signin.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <cerrno>
#include <functional>
#include <memory>
#include <signal.h>
#include <unistd.h>

#include "accountrecord.h"
#include "accounts.h"
#include "controlcommands.h"
#include "fixcommand.h"
#include "fixstate.h"
#include "machineguard.h"
#include "ownclient.h"
#include "syncconfig.h"

namespace {

// listremotes, config dump, config delete and the lsjson check.
constexpr int kQuickTimeoutMs = 60 * 1000;

// The rclone a SIGTERM or SIGINT stops: the window's Cancel, the window
// closing, or Ctrl+C in a terminal. Only rclone is stopped, so the command
// itself lives on to remove the half-made remote; the signal never reaches
// the browser, which xdg-open may have started in the same process group.
volatile sig_atomic_t g_rclone = 0;
volatile sig_atomic_t g_stopped = 0;

extern "C" void stopRclone(int) {
    g_stopped = 1;
    const pid_t pid = g_rclone;
    if (pid > 0)
        ::kill(pid, SIGTERM);  // async-signal-safe
}

// Installs the handler for one sign-in and puts the previous ones back, since
// the tests run the command inside their own process.
class StopOnSignal {
public:
    StopOnSignal() {
        g_rclone = 0;
        g_stopped = 0;
        struct sigaction action {};
        action.sa_handler = stopRclone;
        sigemptyset(&action.sa_mask);
        sigaction(SIGTERM, &action, &m_term);
        sigaction(SIGINT, &action, &m_int);
    }
    ~StopOnSignal() {
        sigaction(SIGTERM, &m_term, nullptr);
        sigaction(SIGINT, &m_int, nullptr);
        g_rclone = 0;
    }
    StopOnSignal(const StopOnSignal &) = delete;
    StopOnSignal &operator=(const StopOnSignal &) = delete;

private:
    struct sigaction m_term {}, m_int {};
};

bool stopped() { return g_stopped != 0; }

using LineSink = std::function<void(const QString &)>;

struct Ran {
    bool ended = false;  // exited by itself, within the time given
    int code = -1;
    QByteArray output;
    QString error;  // the last line rclone wrote on stderr, or why it did not run
};

// rclone with stdin on /dev/null, so every question rclone config would ask
// takes its default and only the browser is left (tried with rclone 1.75.2).
// Its stdout is kept in memory only: config create and update can print the
// finished section, client and token included. Each stderr line goes to
// onLine as it comes; a stoppable run is the one a signal stops.
Ran runRclone(const QString &rclone, const QStringList &arguments, int timeoutMs, bool stoppable = false,
              const LineSink &onLine = {}) {
    Ran ran;
    if (rclone.isEmpty()) {
        ran.error = "rclone was not found on PATH";
        return ran;
    }
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.start(rclone, arguments);
    if (!process.waitForStarted(timeoutMs)) {
        ran.error = "rclone did not start";
        return ran;
    }
    if (stoppable) {
        g_rclone = static_cast<sig_atomic_t>(process.processId());
        if (stopped())  // the signal came before the pid was known
            ::kill(static_cast<pid_t>(process.processId()), SIGTERM);
    }
    QByteArray pending;
    QString last;
    const auto drain = [&] {
        pending += process.readAllStandardError();
        qsizetype newline;
        while ((newline = pending.indexOf('\n')) >= 0) {
            const QString line = QString::fromUtf8(pending.left(newline)).trimmed();
            pending.remove(0, newline + 1);
            if (line.isEmpty())
                continue;
            last = line;
            if (onLine)
                onLine(line);
        }
    };
    QElapsedTimer clock;
    clock.start();
    bool timedOut = false;
    while (process.state() != QProcess::NotRunning) {
        process.waitForFinished(200);
        drain();
        if (process.state() != QProcess::NotRunning && clock.elapsed() > timeoutMs) {
            timedOut = true;
            process.kill();
            process.waitForFinished(1000);
            break;
        }
    }
    if (stoppable)
        g_rclone = 0;
    drain();
    pending = pending.trimmed();
    if (!pending.isEmpty())
        last = QString::fromUtf8(pending);
    if (timedOut) {
        ran.error = "timeout";
        return ran;
    }
    ran.ended = process.exitStatus() == QProcess::NormalExit;
    ran.code = process.exitCode();
    ran.output = process.readAllStandardOutput();
    ran.error = last.isEmpty() ? QString("rclone exited with %1").arg(ran.code) : last;
    return ran;
}

bool succeeded(const Ran &ran) { return ran.ended && ran.code == 0; }

// rclone's errors can quote the client it was given; they reach the window
// and the terminal only without it.
QString scrubbed(QString text, const std::optional<OAuthClient> &client) {
    if (client) {
        if (!client->id.isEmpty())
            text.replace(client->id, "<client id>");
        if (!client->secret.isEmpty())
            text.replace(client->secret, "<client secret>");
    }
    return text;
}

// "--config <file>" (or "--config=<file>") from the config's flags: the
// remote lives in that rclone.conf, not in the default one.
QStringList configFlags(const QStringList &flags) {
    for (qsizetype i = 0; i < flags.size(); ++i) {
        if (flags.at(i) == "--config" && i + 1 < flags.size())
            return {"--config", flags.at(i + 1)};
        if (flags.at(i).startsWith("--config="))
            return {"--config", flags.at(i).mid(9)};
    }
    return {};
}

// The section of one remote in "rclone config dump" (plus flags, the
// account's --config when it has one), read in memory only: it holds the
// token.
QJsonObject remoteSection(const QString &rclone, const QString &name, const QStringList &flags, QString *error) {
    const Ran dump = runRclone(rclone, QStringList{"config", "dump"} + flags, kQuickTimeoutMs);
    if (!succeeded(dump)) {
        *error = QString("rclone config dump failed: %1").arg(dump.error);
        return {};
    }
    const QJsonDocument document = QJsonDocument::fromJson(dump.output);
    if (!document.isObject()) {
        *error = "rclone config dump did not print a JSON object";
        return {};
    }
    return document.object().value(name).toObject();
}

// A remote DriveSync made: Google Drive with this build's client under the
// name create gives it, by the account record's rule (classifyRemote), which
// needs the name. Anything else of that name is the user's own and is never
// taken or removed.
bool madeByDriveSync(const QJsonObject &section, const QString &name, const std::optional<OAuthClient> &client) {
    return classifyRemote(section, name, QString(), client).madeByDriveSync;
}

int answer(bool json, const QString &error, const QJsonObject &extra, QTextStream &out, QTextStream &err) {
    if (!json)
        return commandAnswer(false, error, out, err);
    QJsonObject object{{"ok", error.isEmpty()}, {"error", error}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        object.insert(it.key(), it.value());
    out << QJsonDocument(object).toJson(QJsonDocument::Compact) << "\n";
    out.flush();
    return error.isEmpty() ? 0 : 1;
}

// After a sign-in, one listing of the top folder proves that the token works
// and that the Drive API answers for this client.
QString checkToken(const SignInTools &tools, const QString &name, const QStringList &flags = {}) {
    const Ran list = runRclone(tools.rclone, QStringList{"lsjson", name + ":", "--max-depth", "1", "--dirs-only"} + flags,
                               kQuickTimeoutMs);
    if (succeeded(list))
        return QString();
    return QString("Google accepted the sign-in, but Drive did not answer: %1").arg(scrubbed(list.error, tools.client));
}

QString signInFailure(const Ran &ran, const SignInTools &tools) {
    if (stopped())
        return "the sign-in was stopped before it finished";
    if (ran.error == "timeout")
        return QString("the browser sign-in did not finish within %1 minutes").arg(tools.timeoutMs / 60000.0, 0, 'g', 3);
    return QString("the Google sign-in did not finish: %1").arg(scrubbed(ran.error, tools.client));
}

// The browser flow on an existing remote, with the client it was made with.
QString signInAgain(const SignInTools &tools, const QString &name, const QStringList &flags, const QString &page,
                    const LineSink &onLine) {
    const Ran ran = runRclone(tools.rclone, refreshTokenArguments(name, page) + flags, tools.timeoutMs, true, onLine);
    if (!succeeded(ran) || stopped())
        return signInFailure(ran, tools);
    return checkToken(tools, name, flags);
}

QString deleteRemote(const SignInTools &tools, const QString &name, const QStringList &flags) {
    const Ran ran = runRclone(tools.rclone, QStringList{"config", "delete", name} + flags, kQuickTimeoutMs);
    return succeeded(ran) ? QString() : QString("could not remove the half-made remote %1: %2").arg(name, ran.error);
}

// A new user: the kNewRemoteName remote, created through the browser. Any
// failure, a kill at the timeout or a stop by signal included, removes the
// section rclone wrote before it opened the browser, so the next sign-in
// starts clean. A remote of that name DriveSync made before is used when its
// token works, signed in again when it does not, and made again when it has
// no token at all (a sign-in cut short by SIGKILL). It runs with no
// DriveSync config, so in rclone's default file: no --config to pass on.
QString create(const SignInTools &tools, const QString &page, QJsonObject *extra, const LineSink &onLine) {
    if (!tools.client)
        return "this build has no Google client, so it cannot sign in; DriveSync has to be built with "
               "src/oauthclient.local.h (see src/oauthclient.local.h.example)";
    const QString name = kNewRemoteName;
    const QStringList flags;
    const Ran remotes = runRclone(tools.rclone, QStringList{"listremotes"} + flags, kQuickTimeoutMs);
    if (!succeeded(remotes))
        return QString("rclone listremotes failed: %1").arg(remotes.error);
    if (QString::fromUtf8(remotes.output).split('\n').contains(name + ":")) {
        QString error;
        const QJsonObject section = remoteSection(tools.rclone, name, flags, &error);
        if (!error.isEmpty())
            return error;
        if (!madeByDriveSync(section, name, tools.client)) {
            extra->insert("reason", "remoteExists");
            return QString("rclone already has a remote named %1 that DriveSync did not make, and DriveSync never "
                           "takes or overwrites it; to sign in with DriveSync, remove it with: rclone config delete %1")
                .arg(name);
        }
        if (!section.value("token").toString().isEmpty())
            return checkToken(tools, name, flags).isEmpty() ? QString() : signInAgain(tools, name, flags, page, onLine);
        if (const QString cleanup = deleteRemote(tools, name, flags); !cleanup.isEmpty())
            return cleanup;
    }
    const Ran ran =
        runRclone(tools.rclone, createRemoteArguments(name, *tools.client, page) + flags, tools.timeoutMs, true, onLine);
    QString error = succeeded(ran) && !stopped() ? checkToken(tools, name, flags) : signInFailure(ran, tools);
    if (error.isEmpty())
        return QString();
    if (const QString cleanup = deleteRemote(tools, name, flags); !cleanup.isEmpty())
        error += "; " + cleanup;
    return error;
}

// What a sign-in cut short leaves: DriveSync's own section without a token.
// Only before DriveSync runs drive-sync (so in rclone's default file); after
// that the remote is the config's.
QString abandon(const BackendPaths &paths, const SignInTools &tools) {
    if (!paths.config.isEmpty() && QFile::exists(paths.config))
        return QString();
    const QString name = kNewRemoteName;
    const QStringList flags;
    QString error;
    const QJsonObject section = remoteSection(tools.rclone, name, flags, &error);
    if (!error.isEmpty())
        return error;
    if (!madeByDriveSync(section, name, tools.client) || !section.value("token").toString().isEmpty())
        return QString();
    return deleteRemote(tools, name, flags);
}

// Signing in again on an account in accounts mode (spec 12, "Identity"):
// the browser may come back with any Google account, so the account's My
// Drive root id is checked afterwards against the one its record stores.
constexpr char kBusyRefusal[] = "a run of this account is under way; sign in when it ends";
constexpr char kOtherAccountRefusal[] = "the browser signed in to another Google account than the one this folder "
                                        "syncs with; sign in again with that account";
constexpr char kIdentityLockRefusal[] = "DriveSync is checking this account; try again in a minute";
constexpr char kUncheckedRefusal[] = "DriveSync could not check which Google account the sign-in returned: ";
constexpr char kPathsMovedRefusal[] = "the account's folders moved while DriveSync waited for them; try again";

// Why a run of the account, or a step of its fix, could change the token
// now (a service in deactivating is still in notify, its ExecStopPost), or
// empty. *busy says a unit was at work; a systemd that cannot be asked
// refuses too, since then nobody can say.
QString unitsAtWork(const BackendPaths &paths, bool *busy) {
    *busy = false;
    for (const QString &unit : {paths.serviceUnit, paths.fixUnit}) {
        QString error;
        const QString state = unitState(paths, unit, &error);
        if (!error.isEmpty())
            return QString("cannot tell whether a run of this account is under way: %1").arg(error);
        if (unitBusy(state)) {
            *busy = true;
            return kBusyRefusal;
        }
    }
    return QString();
}

// The hold file as it was before the sign-in wrote its pending hold.
struct HoldBefore {
    bool existed = false;
    QByteArray bytes;
};

// A sign-in that changed nothing puts the hold back as it was, byte for
// byte (a file that did not read comes back as it was too), or removes the
// pending one when there was none. Only an identity operation writes the
// hold, and this one holds identity.lock, so nothing else wrote it since.
QString putHoldBack(const BackendPaths &paths, const HoldBefore &before) {
    const AccountWriteLock lock(paths);
    if (!lock.refusal().isEmpty())
        return lock.refusal();
    if (lock.stale())
        return kPathsMovedRefusal;
    const QString file = identityHoldPath(paths.appState);
    if (!before.existed)
        return clearIdentityHold(paths.appState) ? QString() : QString("cannot remove %1").arg(file);
    QSaveFile out(file);
    if (!out.open(QIODevice::WriteOnly) || out.write(before.bytes) != before.bytes.size() || !out.commit())
        return QString("cannot write %1: %2").arg(file, out.errorString());
    return QString();
}

// why, and when the hold could not be put back, that too: the pending hold
// then stays, and reads as unchecked once this command is gone.
QString refusedPuttingHoldBack(const BackendPaths &paths, const HoldBefore &before, const QString &why) {
    const QString error = putHoldBack(paths, before);
    return error.isEmpty() ? why : why + "; " + error;
}

// What the sign-in ends in once the token may have changed: the read's root
// id against the record's, under the account's lock. No id stored yet: it
// is stored, and the hold goes. The same id: the hold goes. Another id: the
// account is held as otherAccount. No answer: held as unchecked, with the
// read's reason. When nothing can be written, the pending hold stays, which
// reads as unchecked once this command is gone.
QString settleSignIn(const BackendPaths &paths, const RootIdRead &read, QJsonObject *extra) {
    const AccountWriteLock lock(paths);
    if (!lock.refusal().isEmpty())
        return lock.refusal();
    if (lock.stale())
        return kPathsMovedRefusal;
    const auto hold = [&](const QString &cause, const QString &reason, const QString &refusal) {
        extra->insert("reason", cause);
        IdentityHold held;
        held.cause = cause;
        held.since = QDateTime::currentDateTimeUtc();
        held.reason = reason;
        QString error;
        return writeIdentityHold(paths.appState, held, &error) ? refusal : refusal + "; " + error;
    };
    const auto unchecked = [&](const QString &reason) { return hold("unchecked", reason, kUncheckedRefusal + reason); };
    if (read.id.isEmpty())
        return unchecked(read.error.isEmpty() ? QString("rclone printed no My Drive root id") : read.error);
    QString error;
    auto record = readAccountRecord(paths.accountRecord, &error);
    if (!record)
        return unchecked(error);
    if (record->driveRootId.isEmpty()) {
        record->driveRootId = read.id;
        if (!writeAccountRecord(paths.accountRecord, *record, &error))
            return unchecked(error);
    } else if (record->driveRootId != read.id) {
        return hold("otherAccount", QString(), kOtherAccountRefusal);
    }
    return clearIdentityHold(paths.appState) ? QString()
                                             : QString("cannot remove %1").arg(identityHoldPath(paths.appState));
}

// Sign in again on an account in accounts mode. In order: the first look
// at the units (a run going on now refuses before any rclone call); the
// section (one with no identity is refused before anything is held); the
// account's identity.lock, waited for; the record, which must name the
// config's remote; the pending hold under AccountWriteLock, so run-condition
// skips every tick from here; the units again; the token, read in memory;
// rclone's browser flow; the token again. A sign-in that changed nothing
// (the token as it was, and the flow cancelled, failed or stopped) puts
// the hold back as it was; otherwise the read decides (settleSignIn). Every
// rclone call carries the account's --config and nothing else of the
// config's flags. *moved: the account's paths moved before anything was
// held, so main resolves again and runs the command once more.
QString signInAgainChecked(const BackendPaths &paths, const SignInTools &tools, const SyncConfig &config,
                           const QString &page, const LineSink &onLine, QJsonObject *extra, bool *moved) {
    const QString name = remoteName(config.remote);
    const QStringList flags = configFlags(config.rcloneFlags);
    IdentityTools identity;
    identity.rclone = tools.rclone;
    identity.scrub = tools.client;

    bool busy = false;
    if (const QString why = unitsAtWork(paths, &busy); !why.isEmpty()) {
        if (busy)
            extra->insert("reason", "busy");
        return why;
    }
    QJsonObject sections;
    if (const QString error = dumpRcloneSections(tools.rclone, flags, identity.dumpTimeoutMs, &sections);
        !error.isEmpty())
        return error;
    if (const QString reason = identityUnsupportedReason(sections, name); !reason.isEmpty())
        return reason;

    // A SIGTERM while this waits ends the command at once, with nothing
    // written; from the handler on, it stops rclone alone, so the hold
    // written below is always resolved.
    const IdentityLock identityLock(paths.appState, tools.identityLockWaitMs);
    if (!identityLock.held())
        return kIdentityLockRefusal;
    const StopOnSignal stopOnSignal;
    RecordTools recordTools;
    recordTools.rclone = tools.rclone;
    recordTools.shipped = tools.client;
    if (const QString error = ensureAccountRecord(paths, recordTools); !error.isEmpty())
        return error;
    QString error;
    const auto record = readAccountRecord(paths.accountRecord, &error);
    if (!record)
        return error;
    // The id is stored for the record's remote and read through the
    // config's: when they differ, neither vouches for the other.
    if (record->remote != name || record->rcloneConfig != rcloneConfigFile(config.rcloneFlags))
        return "the account record names another remote than the account's config";
    if (stopped())
        return "the sign-in was stopped before it finished";

    HoldBefore before;
    {
        const AccountWriteLock lock(paths);
        if (!lock.refusal().isEmpty())
            return lock.refusal();
        if (lock.stale()) {
            *moved = true;
            return kPathsMovedRefusal;
        }
        const QDateTime now = QDateTime::currentDateTimeUtc();
        const IdentityHold current = readIdentityHold(paths.appState, paths.proc, now);
        IdentityHold pending;
        pending.cause = "pending";
        pending.since = now;
        pending.pid = QCoreApplication::applicationPid();
        if (current.present) {
            QFile file(identityHoldPath(paths.appState));
            if (!file.open(QIODevice::ReadOnly))
                return QString("%1 cannot be read: %2").arg(file.fileName(), file.errorString());
            before = {true, file.readAll()};
            // A pending hold read here, live or not, is a sign-in that
            // stopped: none can run beside this one, which holds the lock.
            pending.previousCause = current.cause == "otherAccount" ? "otherAccount" : "unchecked";
            if (current.cause != "otherAccount")
                pending.previousReason = current.live ? QString(kSignInStoppedReason) : current.reason;
        }
        if (!writeIdentityHold(paths.appState, pending, &error))
            return error;
    }

    // A run that started before the hold existed is caught here; none can
    // start after it.
    if (const QString why = unitsAtWork(paths, &busy); !why.isEmpty()) {
        if (busy)
            extra->insert("reason", "busy");
        return refusedPuttingHoldBack(paths, before, why);
    }
    QJsonObject sectionsBefore;
    if (const QString dumpError = dumpRcloneSections(tools.rclone, flags, identity.dumpTimeoutMs, &sectionsBefore);
        !dumpError.isEmpty())
        return refusedPuttingHoldBack(paths, before, dumpError);
    if (const QString reason = identityUnsupportedReason(sectionsBefore, name); !reason.isEmpty())
        return refusedPuttingHoldBack(paths, before, reason);
    const QJsonObject section = sectionsBefore.value(name).toObject();

    const Ran ran = runRclone(tools.rclone, refreshTokenArguments(name, page) + flags, tools.timeoutMs, true, onLine);
    const bool flowEnded = succeeded(ran) && !stopped();
    // The token compared in memory: a dump that does not read after the
    // flow cannot show it unchanged, so the read below decides.
    QJsonObject sectionsAfter;
    const bool unchanged =
        dumpRcloneSections(tools.rclone, flags, identity.dumpTimeoutMs, &sectionsAfter).isEmpty()
        && sectionsAfter.value(name).toObject().value("token") == section.value("token");
    if (unchanged && !flowEnded)
        return refusedPuttingHoldBack(paths, before, scrubbedOfSecrets(signInFailure(ran, tools), tools.client, section));
    // The token changed, or the flow ended well (when the token reads the
    // same, the read is the token's check that checkToken was): the read's
    // listing proves the token and names its Google account.
    return settleSignIn(paths, readDriveRootId(identity, name, flags), extra);
}

// A new account with the user's own client (step 5.3, Task 9): signin
// --new --own-client. The remote is named after the account, and lives in
// the account's own rclone.conf.
constexpr char kNeedsOwnClient[] = "signin --new needs --own-client: every new account signs in with a Google client "
                                   "of your own, given on stdin as {\"clientId\": ..., \"clientSecret\": ...} or as "
                                   "the file Google downloads for a Desktop app client";
constexpr char kStoppedRefusal[] = "the sign-in was stopped before it finished";

QString newRemoteName(const QString &id) { return "drive-sync-" + id; }

// The resolver's roots, from the paths chooseAccounts gives signin --new
// (the view with no account): the same roots and base, so the new
// account's paths are the ones the resolver computes.
AccountRoots rootsOf(const BackendPaths &paths) {
    AccountRoots roots;
    roots.configRoot = paths.configRoot;
    roots.stateRoot = paths.stateRoot;
    roots.base = paths;
    return roots;
}

// Why the new account's config folder cannot be made, or empty. It may be
// missing, empty, or hold an unfinished add (an account.json DriveSync
// made, and its rclone.conf) and nothing else: anything more is someone
// else's, and nothing is removed.
QString configFolderRefusal(const AccountRoots &roots, const BackendPaths &account) {
    const QString folder = QFileInfo(account.accountRecord).path();
    const QFileInfo info(folder);
    if (!info.exists() && !info.isSymLink())
        return QString();
    if (!info.isDir() || info.isSymLink())
        return QString("%1 is not a folder DriveSync made; nothing was changed").arg(folder);
    const bool unfinished = isUnfinishedAdd(roots, account.id);
    for (const QString &name :
         QDir(folder).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::Name)) {
        if (unfinished && (name == "account.json" || name == "rclone.conf"))
            continue;
        return QString("%1 holds %2, which DriveSync did not write; nothing was changed").arg(folder, name);
    }
    return QString();
}

// The unfinished add, by the paths the resolver computes: the account's
// rclone.conf and its record, then its config folder when nothing else is
// left in it. Never a path a record names, so never rclone's shared file.
QString removeUnfinishedAdd(const BackendPaths &account) {
    QStringList failed;
    for (const QString &file : {accountRcloneConfigPath(account.configRoot, account.id), account.accountRecord}) {
        const QFileInfo info(file);
        if ((info.exists() || info.isSymLink()) && !QFile::remove(file))
            failed << file;
    }
    QDir().rmdir(QFileInfo(account.accountRecord).path());  // only when empty
    return failed.isEmpty() ? QString() : QString("could not remove %1").arg(failed.join(", "));
}

// What went wrong, and the unfinished add removed, under the account's
// lock as every writer of its files: a later signin --new signs in again
// from the start. Removed whatever the lock says (the move, or paths that
// moved): the account's own computed files gone is the safe state. Never
// called while this process holds that lock.
QString failedNewAccount(const BackendPaths &account, const QString &why) {
    const AccountWriteLock lock(account);
    const QString cleanup = removeUnfinishedAdd(account);
    return cleanup.isEmpty() ? why : why + "; " + cleanup;
}

// The root id into the new account's record, under its lock; why not, or
// empty.
QString storeNewRootId(const BackendPaths &account, const QString &id) {
    const AccountWriteLock lock(account);
    if (!lock.refusal().isEmpty())
        return lock.refusal();
    if (lock.stale())
        return kPathsMovedRefusal;
    QString error;
    auto record = readAccountRecord(account.accountRecord, &error);
    if (!record)
        return error;
    record->driveRootId = id;
    return writeAccountRecord(account.accountRecord, *record, &error) ? QString() : error;
}

// Under the takeover lock: the id (account1 while no account is listed),
// the new account's identity.lock (kept by the caller to the end), its
// config folder made 0700 after an unfinished add is removed, then its
// record and its rclone.conf, all before rclone runs. *account gets the
// new account's paths once anything may have been written.
QString makeNewAccount(const BackendPaths &paths, const OAuthClient &client, BackendPaths *account,
                       std::unique_ptr<IdentityLock> *identity) {
    const AccountRoots roots = rootsOf(paths);
    QString error;
    if (!takeTakeoverLock(roots.stateRoot, &error))
        return error;
    const auto unlock = qScopeGuard([&roots] { releaseTakeoverLock(roots.stateRoot); });
    // Again with the lock held: an account may have been made meanwhile.
    const AccountSet set = resolveAccounts(roots);
    if (set.mode != "accounts" || !set.accounts.isEmpty() || moveInProgress(roots.stateRoot))
        return "the accounts changed while DriveSync started; try again";
    const QString id = "account1";
    const BackendPaths target = newAccountPaths(roots, id);
    *identity = std::make_unique<IdentityLock>(target.appState);
    if (!(*identity)->held())
        return QString("another sign-in of %1 is under way").arg(id);
    const AccountWriteLock lock(target);
    if (!lock.refusal().isEmpty())
        return lock.refusal();
    if (lock.stale())
        return kPathsMovedRefusal;
    if (const QString refusal = configFolderRefusal(roots, target); !refusal.isEmpty())
        return refusal;
    // From here every failure removes what is there: an unfinished add is
    // never reused, since a working token would add whichever Google
    // account it held.
    *account = target;
    if (isUnfinishedAdd(roots, id))
        if (const QString cleanup = removeUnfinishedAdd(target); !cleanup.isEmpty())
            return cleanup;
    const QString folder = QFileInfo(target.accountRecord).path();
    if (!QDir().mkpath(QFileInfo(folder).path()))
        return QString("cannot make %1").arg(QFileInfo(folder).path());
    if (const QString why = makePrivateFolder(folder); !why.isEmpty())
        return why;
    AccountRecord record;
    record.remote = newRemoteName(id);
    record.rcloneConfig = accountRcloneConfigPath(target.configRoot, id);
    record.madeByDriveSync = true;
    record.client = "own";
    if (!writeAccountRecord(target.accountRecord, record, &error))
        return error;
    return writeOwnClientConfig(record.rcloneConfig, record.remote, client);
}

// signin --new --own-client, as runSignInCommand describes it. announce
// prints the account's id before rclone starts.
QString signInNew(const BackendPaths &paths, const SignInTools &tools, const QString &page, const LineSink &onLine,
                  const std::function<void(const QString &)> &announce) {
    if (paths.configRoot.isEmpty() || paths.stateRoot.isEmpty())
        return "signin --new needs DriveSync's config and state folders";
    const AccountRoots roots = rootsOf(paths);
    const AccountSet set = resolveAccounts(roots);
    // Legacy mode writes nothing of 5.3: an accounts/ folder made beside the
    // single config would leave the machine with no account at all.
    if (set.mode == "legacy")
        return QString("signin --new needs the accounts layout, and this machine still runs %1; DriveSync moves it to "
                       "account1 first")
            .arg(roots.configRoot + "/config.json");
    if (moveInProgress(roots.stateRoot))
        return "DriveSync is moving to accounts; try again in a minute";
    if (!set.accounts.isEmpty()) {
        QStringList ids;
        for (const BackendPaths &account : set.accounts)
            ids << account.id;
        return QString("DriveSync already syncs %1; adding another account comes in a later version").arg(ids.join(", "));
    }
    if (takeoverLockHeld(roots.stateRoot, paths.proc))
        return "a takeover is running; sign in when it ends";
    const BackendPaths planned = newAccountPaths(roots, "account1");
    if (const QString refusal = machineGuardRefusal(planned, SyncConfig()); !refusal.isEmpty())
        return refusal;
    // The client last before anything is written, from stdin only.
    QString error;
    const auto client =
        parseOwnClient(tools.readStdin ? tools.readStdin(kOwnClientMaxBytes + 1) : QByteArray(), &error);
    if (!client)
        return error;

    // A SIGTERM from here stops rclone alone, and the add is removed.
    const StopOnSignal stopOnSignal;
    BackendPaths account;
    std::unique_ptr<IdentityLock> identity;
    if (const QString why = makeNewAccount(paths, *client, &account, &identity); !why.isEmpty())
        return account.id.isEmpty() ? why : failedNewAccount(account, why);
    if (stopped())
        return failedNewAccount(account, kStoppedRefusal);
    announce(account.id);

    // The client rclone was given is the user's: kept out of every text.
    SignInTools own = tools;
    own.client = client;
    const QString name = newRemoteName(account.id);
    const QStringList flags{"--config", accountRcloneConfigPath(account.configRoot, account.id)};
    const LineSink scrubbedLines = [&](const QString &line) {
        if (onLine)
            onLine(scrubbed(line, client));
    };
    const Ran ran = runRclone(tools.rclone, refreshTokenArguments(name, page) + flags, tools.timeoutMs, true, scrubbedLines);
    if (!succeeded(ran) || stopped())
        return failedNewAccount(account, scrubbed(signInFailure(ran, own), tools.client));
    // The listing is the token's check, and its debug line names the root.
    IdentityTools identityTools;
    identityTools.rclone = tools.rclone;
    identityTools.scrub = client;
    const RootIdRead read = readDriveRootId(identityTools, name, flags);
    if (stopped())
        return failedNewAccount(account, kStoppedRefusal);
    if (read.id.isEmpty())
        return failedNewAccount(account, read.error.isEmpty() ? QString("rclone printed no My Drive root id") : read.error);
    if (const QString why = storeNewRootId(account, read.id); !why.isEmpty())
        return failedNewAccount(account, why);
    return QString();
}

// signin --account <id> --abandon on an unfinished add: its two files go,
// by the paths the resolver computes, and its config folder when empty.
// Refused while a signin --new of it runs (its identity.lock), and when a
// config.json is there after all.
QString abandonUnfinishedAdd(const BackendPaths &account) {
    const IdentityLock identity(account.appState);
    if (!identity.held())
        return QString("a sign-in of %1 is under way; nothing was removed").arg(account.id);
    const AccountWriteLock lock(account);
    if (!lock.refusal().isEmpty())
        return lock.refusal();
    if (QFileInfo::exists(account.config))
        return QString("%1 has a config (%2), so it is no unfinished add; nothing was removed")
            .arg(account.id, account.config);
    if (!isUnfinishedAdd(rootsOf(account), account.id))
        return QString("%1 holds no unfinished add; nothing was removed").arg(QFileInfo(account.accountRecord).path());
    return removeUnfinishedAdd(account);
}

QString tr(const char *text) { return QCoreApplication::translate("SignIn", text); }

// The page for one sign-in, in a private file (0600) that lives as long as
// the command: rclone reads it when the browser comes back. When it cannot
// be written, path() is empty and rclone shows its own page; a missing file
// would stop rclone before the browser opens.
class SignInPageFile {
public:
    explicit SignInPageFile(const QString &language)
        : m_file(QDir::tempPath() + "/drive-sync-signin-XXXXXX.html") {
        const QByteArray page = signInPage(language);
        if (page.isEmpty() || !m_file.open() || m_file.write(page) != page.size() || !m_file.flush())
            return;
        m_path = m_file.fileName();
    }
    QString path() const { return m_path; }

private:
    QTemporaryFile m_file;
    QString m_path;
};

// rclone's "go to the following link: http://127.0.0.1:53682/auth?state=..."
// line, for a browser xdg-open could not open.
QString browserLink(const QString &line) {
    static const QString marker = "go to the following link: ";
    const qsizetype at = line.indexOf(marker);
    return at < 0 ? QString() : line.mid(at + marker.size()).trimmed();
}

}  // namespace

QString remoteName(const QString &remote) { return remote.section(':', 0, 0); }

QStringList createRemoteArguments(const QString &name, const OAuthClient &client, const QString &page) {
    QStringList arguments{"config", "create", name, "drive", "client_id", client.id, "client_secret", client.secret, "scope", "drive"};
    if (!page.isEmpty())
        arguments << "config_template_file" << page;
    return arguments;
}

QStringList refreshTokenArguments(const QString &name, const QString &page) {
    QStringList arguments{"config", "update", name, "config_refresh_token", "true"};
    if (!page.isEmpty())
        arguments << "config_template_file" << page;
    return arguments;
}

QByteArray signInPage(const QString &language) {
    QFile templateFile(":/signin-page.html");
    QFile logoFile(":/signin-logo.svg");
    if (!templateFile.open(QIODevice::ReadOnly) || !logoFile.open(QIODevice::ReadOnly))
        return {};
    // Comments go, so the served page carries none of the notes for
    // maintainers; the logo's <desc> is one of those too.
    static const QRegularExpression comment("<!--.*?-->\\s*", QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression description("<desc>.*?</desc>\\s*", QRegularExpression::DotMatchesEverythingOption);
    QString page = QString::fromUtf8(templateFile.readAll()).remove(comment);
    const QString logo = QString::fromUtf8(logoFile.readAll()).remove(comment).remove(description).trimmed();
    const auto text = [](const QString &value) {
        return value.toHtmlEscaped().replace('{', "&#123;").replace('}', "&#125;");
    };
    page.replace("@LANG@", text(language));
    page.replace("@OK_TITLE@", text(tr("You can go back to DriveSync")));
    page.replace("@OK_TEXT@", text(tr("DriveSync finishes the sign-in and shows how it went.")));
    page.replace("@CLOSE_TAB@", text(tr("You can close this tab.")));
    page.replace("@ERROR_TITLE@", text(tr("Google did not complete the sign-in")));
    page.replace("@ERROR_TEXT@", text(tr("Go back to DriveSync and try again.")));
    // Last, so no marker inside the logo could be taken for one of ours.
    page.replace("@LOGO@", logo);
    return page.toUtf8();
}

SignInTools SignInTools::defaults() {
    SignInTools tools;
    tools.rclone = QStandardPaths::findExecutable("rclone");
    tools.client = shippedOAuthClient();
    // The real stdin, up to its end or limit bytes, whichever comes first.
    tools.readStdin = [](qint64 limit) {
        QByteArray bytes;
        char buffer[4096];
        while (bytes.size() < limit) {
            const ssize_t got = ::read(STDIN_FILENO, buffer, size_t(qMin<qint64>(sizeof buffer, limit - bytes.size())));
            if (got > 0)
                bytes.append(buffer, got);
            else if (got == 0 || errno != EINTR)
                break;
        }
        return bytes;
    };
    return tools;
}

int runSignInCommand(const QStringList &arguments, const BackendPaths &paths, const SignInTools &tools, QTextStream &out,
                     QTextStream &err) {
    QStringList rest = arguments;
    const bool json = rest.removeAll("--json") > 0;
    const bool abandoning = rest.removeAll("--abandon") > 0;
    const bool newAccount = rest.removeAll("--new") > 0;
    const bool ownClient = rest.removeAll("--own-client") > 0;
    if (!rest.isEmpty() || (abandoning && newAccount) || (ownClient && !newAccount)) {
        err << "usage: drive-sync signin [--abandon] [--json]\n"
               "       drive-sync signin --new --own-client [--json]    (the client on stdin)\n";
        return 1;
    }
    if (newAccount && !ownClient)
        return answer(json, kNeedsOwnClient, {}, out, err);
    if (abandoning) {
        // --account <id> --abandon names an unfinished add (chooseAccounts
        // gives its paths, which have no config yet).
        if (paths.accountsMode && !paths.id.isEmpty() && !QFileInfo::exists(paths.config))
            return answer(json, abandonUnfinishedAdd(paths), {}, out, err);
        return answer(json, abandon(paths, tools), {}, out, err);
    }
    // A step of a fix at work reads and writes the remote; a sign-in in the
    // middle would change the token under it. A fix that waits for the user,
    // or stopped (on this very token, say), lets it through.
    if (fixPresent(paths.appState) && fixWorking(readFix(paths.appState).step))
        return answer(json, "a fix is under way; sign in when it ends", {}, out, err);
    if (takeoverLockHeld(paths.globalState(), paths.proc))
        return answer(json, "a takeover is running; sign in when it ends", {}, out, err);
    // On a machine whose check says no (the emergency home), a sign-in would
    // set up or change the remote of a folder that is not the one to sync.
    const auto current = QFile::exists(paths.config) ? loadSyncConfig(paths.config, nullptr) : std::nullopt;
    if (const QString refusal = machineGuardRefusal(paths, current.value_or(SyncConfig())); !refusal.isEmpty())
        return answer(json, refusal, {}, out, err);
    // The link goes out as soon as rclone prints it, before the final answer:
    // the window shows it, so a browser that did not open is no dead wait.
    const LineSink onLine = [&](const QString &line) {
        const QString link = scrubbed(browserLink(line), tools.client);
        if (link.isEmpty())
            return;
        if (json) {
            out << QJsonDocument(QJsonObject{{"link", link}}).toJson(QJsonDocument::Compact) << "\n";
            out.flush();
        } else {
            err << "drive-sync: if the browser did not open, go to " << link << "\n";
            err.flush();
        }
    };
    const SignInPageFile page(tools.language);
    QJsonObject extra;
    QString error;
    if (newAccount) {
        const auto announce = [&](const QString &id) {
            if (json)
                out << QJsonDocument(QJsonObject{{"account", id}}).toJson(QJsonDocument::Compact) << "\n";
            else
                out << "account " << id << "\n";
            out.flush();
        };
        return answer(json, signInNew(paths, tools, page.path(), onLine, announce), extra, out, err);
    }
    if (!paths.config.isEmpty() && QFile::exists(paths.config)) {
        const auto config = loadSyncConfig(paths.config, &error);
        if (config && paths.accountsMode && !paths.accountRecord.isEmpty()) {
            // Installs its own handler once nothing it leaves can be half done.
            bool moved = false;
            error = signInAgainChecked(paths, tools, *config, page.path(), onLine, &extra, &moved);
            if (moved)
                return kAccountPathsMoved;  // before anything was printed
        } else if (config) {
            // Legacy mode keeps 5.2's sign-in again: no identity check, and
            // nothing of the account record or the hold is ever written.
            const StopOnSignal stopOnSignal;
            error = signInAgain(tools, remoteName(config->remote), configFlags(config->rcloneFlags), page.path(), onLine);
        }
    } else {
        const StopOnSignal stopOnSignal;
        error = create(tools, page.path(), &extra, onLine);
    }
    return answer(json, error, extra, out, err);
}
