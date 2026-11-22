#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QTextStream>
#include <optional>

#include "oauthclient.h"

// backend.h includes snapshot.h, which includes this file for IdentityHold;
// accountrecord.h includes backend.h.
struct BackendPaths;
struct RecordTools;

// An account's Google identity (spec 12, "Identity"): the id of the My Drive
// root folder, which differs from one Google account to another and is what
// a sign-in again is checked against. rclone prints it only on one -vv debug
// line, so the read keeps rclone's stderr in memory, drops its stdout, and
// takes nothing from it but that id or, on a failure, one scrubbed line.

// The id on rclone's line "DEBUG : Google drive root '': 'root_folder_id =
// <id>' - save this in the config to speed up startup", after rclone's date
// and time, with <id> of 8 to 128 characters from [A-Za-z0-9_-]. Empty when
// no line is exactly that, or when two such lines name different ids.
QString parseRootFolderId(const QByteArray &stderrBytes);

struct IdentityTools {
    QString rclone;
    // The client rclone was given, kept out of every text that leaves the
    // read (the shipped one, or the user's own); tests pass a made-up one.
    std::optional<OAuthClient> scrub;
    int readTimeoutMs = 40000;
    int dumpTimeoutMs = 15000;
};

struct RootIdRead {
    QString id;      // never printed by any command
    QString error;   // a fixed text, or "rclone failed: " and one scrubbed line
    bool unsupported = false;  // the section can have no identity; nothing was listed
};

// Why remoteName, among the sections of "rclone config dump", can have no
// identity, or empty: missing, not Google Drive, or setting root_folder_id
// or a non-empty team_drive (the empty one rclone writes after a sign-in is
// fine). The read's first check, and the one a sign-in again makes before it
// holds anything.
QString identityUnsupportedReason(const QJsonObject &sections, const QString &remoteName);

// text with the client and, from a section of "rclone config dump", that
// remote's own client_id, client_secret and tokens replaced by "<client
// id>", "<client secret>" and "<token>", longest first: what rclone says
// about a remote leaves DriveSync only so.
QString scrubbedOfSecrets(QString text, const std::optional<OAuthClient> &client, const QJsonObject &section);

// The account's section first ("rclone config dump" with configFlags): a
// remote that is missing, is not Google Drive, or sets root_folder_id or a
// non-empty team_drive is unsupported, with its reason and no listing. Then
// "rclone -vv lsjson <remoteName>: --max-depth 1 --dirs-only
// --low-level-retries 1" plus configFlags, stdin on /dev/null: the listing
// proves the token works, and its debug line names the root. The id counts
// only when rclone ended well and printed exactly one.
RootIdRead readDriveRootId(const IdentityTools &tools, const QString &remoteName, const QStringList &configFlags);

// How long a browser sign-in may take before "drive-sync signin" stops
// rclone (SignInTools::timeoutMs). A pending hold older than this plus
// kPendingHoldGraceSeconds belongs to no sign-in that can still be running.
inline constexpr int kSignInTimeoutMs = 10 * 60 * 1000;
inline constexpr int kPendingHoldGraceSeconds = 2 * 60;

// The reason a pending hold reads with once no sign-in stands behind it.
inline constexpr char kSignInStoppedReason[] = "the sign-in stopped before DriveSync could check the account";

// The identity hold (spec 12, "Identity"): while it exists, nothing of the
// account reaches its remote. Its causes: "pending" (a sign-in again is
// under way, with that command's pid), "otherAccount" (the browser returned
// another Google account than the one the folder syncs with) and
// "unchecked" (DriveSync could not tell which one, with the reason).
// <appState>/identity-hold.json
QString identityHoldPath(const QString &appState);

struct IdentityHold {
    bool present = false;
    QString cause;           // "pending", "otherAccount" or "unchecked"
    QDateTime since;         // UTC; a retry writes only while it is the one it read
    qint64 pid = 0;          // pending only: the "drive-sync signin" that wrote it
    QString reason;          // unchecked only
    QString previousCause;   // pending only: the hold it replaced ("otherAccount",
    QString previousReason;  // "unchecked"), empty when there was none
    bool live = false;       // a pending hold whose sign-in is still running
};

// No file (or no appState): no hold. A pending hold whose pid is gone, is
// not "drive-sync signin" (argv[0]'s exact base name, then argv[1], read
// under proc), or whose since is invalid, ahead of now or older than the
// sign-in timeout plus the grace reads as "unchecked" with
// kSignInStoppedReason and live false: the token may have changed. A file
// that does not read (not JSON, another version, an unknown cause, an
// unchecked hold with no reason) holds too, "unchecked" with the file named
// in the reason, as a pause that does not read still pauses. Never writes:
// the file stays as it was for the sign-in or the retry that resolves it.
IdentityHold readIdentityHold(const QString &appState, const QString &proc, const QDateTime &now);
// Writes the hold as given (cause, since, and pid and previous for pending,
// reason for unchecked); present and live are not stored. Refuses, writing
// nothing, any hold readIdentityHold would not read back as written. Takes
// no lock: callers hold AccountWriteLock, which also refuses during the move
// to accounts (a second flock on fix.lock in the same process would wait
// for itself).
bool writeIdentityHold(const QString &appState, const IdentityHold &hold, QString *error);
// True also when there was nothing to clear. Callers hold AccountWriteLock.
bool clearIdentityHold(const QString &appState);

// Why a command that reaches the account's remote refuses while the account
// is held, read with readIdentityHold at now; empty when there is no hold.
// One sentence naming the cause, or "a sign-in is under way" while a live
// pending hold's sign-in runs. What it holds (spec 12, "Identity"):
// run-condition, run, sync, the run resume would start, fix --start (and the
// Settings changes that go through it), every fix-run step, folders and
// deletes --allow; never pause, status, accounts, identity or signin.
QString identityHoldRefusal(const BackendPaths &paths, const QDateTime &now);

// How long a sign-in again waits for identity.lock before it refuses
// (SignInTools::identityLockWaitMs): a retry or the first read after a run
// holds it for seconds, another sign-in for as long as its browser.
inline constexpr int kSignInIdentityLockWaitMs = 60 * 1000;

// One identity operation at a time per account (a sign-in again, a retry,
// the first read after a run): an exclusive flock on <appState>/identity.lock,
// held until this goes out of scope. It is taken before the account's
// FixLock (AccountWriteLock), never while one is held, and its descriptor is
// not inherited by rclone. With no waitMs it never waits (a retry and the
// first read skip); a sign-in again waits up to waitMs. held() is false when
// another holds it after that (or the file cannot be opened).
class IdentityLock {
public:
    explicit IdentityLock(const QString &appState, int waitMs = 0);
    ~IdentityLock();
    IdentityLock(const IdentityLock &) = delete;
    IdentityLock &operator=(const IdentityLock &) = delete;
    bool held() const { return m_fd >= 0; }

private:
    int m_fd = -1;
};

// The last first read of the account's root id that stored nothing:
// <appState>/identity-read.json, {"version": 1, "tried", "error"} (Unix
// seconds). It only paces the reads and says why for "drive-sync accounts":
// it never holds anything, and the read that stores the id removes it.
QString identityReadPath(const QString &appState);

struct IdentityReadAttempt {
    QDateTime tried;  // UTC
    QString error;    // a fixed text, or "rclone failed: " and one scrubbed line
};

// No file, or one that does not read (not JSON, another version, no valid
// tried): none, so the next read is due at once.
std::optional<IdentityReadAttempt> readIdentityAttempt(const QString &appState);

// A first read that stored nothing is tried again after the next successful
// run at least this long after it.
inline constexpr int kIdentityReadRetrySeconds = 60 * 60;

// The account's first identity read, from "drive-sync notify" after a run
// whose SERVICE_RESULT is success: the service's ExecStopPost, so systemd
// starts no run of the account while it lasts, and the run just proved the
// token works. Only in accounts mode with a record path, and only while no
// fix, no identity hold (a live sign-in's included), no move journal and no
// takeover lock exist; never while another identity operation holds
// IdentityLock. A record that holds a root id ends it with no rclone call.
// Otherwise, when the last try is more than kIdentityReadRetrySeconds old
// (or ahead of now, or unreadable): ensureAccountRecord, then
// readDriveRootId on the config's remote with its --config alone, and under
// AccountWriteLock either the id stored into the record's empty field (the
// try file removed) or the try written with its error. A record that names
// another remote than the config stores nothing. Never a hold, never a card,
// never a line on stdout or stderr. Writes nothing at all in legacy mode.
void identityAfterRun(const BackendPaths &paths, const RecordTools &record, const IdentityTools &tools,
                      const QDateTime &now);

// What "drive-sync accounts" says of an account's identity: "stored" when
// its record reads and holds a root id, else "missing" with the last try's
// error and time when the try file reads. Legacy mode is always "missing"
// with no try (nothing is read there). Never the id itself.
struct IdentityStatus {
    QString identity;  // "stored" or "missing"
    QString error;
    QDateTime tried;   // invalid when no try was recorded
};
IdentityStatus identityStatus(const BackendPaths &paths);
// What "drive-sync accounts" and "drive-sync identity" say of it: "identity
// stored", "identity not stored yet (<error>, tried <time>)" or "identity
// not read yet", never the id. The try's time is local, in 24 hours like
// the log lines: the commands' text is English and untranslated, as
// rclone's own.
QString identityLine(const BackendPaths &account);

// What a retry of an identity hold found (spec 12, "Identity"). result is
// "stored" (no hold now, and the record holds a root id: one already there,
// or the first one this retry stored as it lifted the hold), "missing" (no
// hold, no id stored yet), "matched" (the read named the stored id and the
// hold went), "otherAccount" or "unchecked" (still held; reason says why
// when the check could not be made), or "skipped" (nothing was checked; the
// hold, if any, is as it was, and reason says why). Never the id.
struct IdentityOutcome {
    QString result;
    QString reason;
};

// One check of a held account, by the watchdog every hour, by the window
// once when it shows a held account, and by "drive-sync identity". Accounts
// mode only, and never for a live pending hold: its sign-in checks the
// account itself. With no hold it only reports what is stored, with no
// rclone call and no file written. Otherwise identity.lock without waiting
// (another check or a sign-in at work skips it), the hold read again, the
// service and the fix unit idle (a unit at work, or a systemd that cannot
// say, skips), the record (written when missing) naming the config's
// remote, then readDriveRootId with the --config pair alone. Under
// AccountWriteLock, and only while the hold file still has the bytes read
// under the lock (a newer hold wins), it settles as a sign-in again does:
// no stored id stores the one read and lifts the hold, the same id lifts
// it, another id holds as otherAccount. A read with no answer keeps an
// otherAccount hold as it is (the token still is that other account's,
// for all a failed check can tell) and holds any other as unchecked with
// the read's reason. A hold that is rewritten keeps the since it had.
IdentityOutcome retryIdentity(const BackendPaths &paths, const RecordTools &record, const IdentityTools &tools,
                              const QDateTime &now);

// "drive-sync identity [--json]", one account: with a hold that is not a
// live pending one, the machine's runOnlyWhen first (a guard that says no,
// or cannot be read, skips the check), then retryIdentity; with no hold,
// what is stored, with no rclone call. --json prints exactly {"ok",
// "error", "identity", "held"}: identity is the outcome's result, held
// whether the account is held afterwards, error why it is still held (or
// the usage), and ok whether error is empty. Without --json, one line on
// stdout, or the error on stderr. Exit 0 when ok. Never the id.
int runIdentityCommand(const QStringList &arguments, const BackendPaths &paths, const RecordTools &record,
                       const IdentityTools &tools, QTextStream &out, QTextStream &err);
