#pragma once

#include <QString>
#include <QStringList>
#include <QTextStream>
#include <functional>
#include <optional>

#include "backend.h"
#include "identity.h"
#include "oauthclient.h"

// "drive-sync signin": Google sign-in through rclone's own browser flow, so
// the token goes from Google to rclone.conf and never through DriveSync.
// With no DriveSync config it creates the rclone remote first setup uses;
// with one, it refreshes the token of the config's remote with that remote's
// own client (a taken-over setup keeps the client it was made with).

// The remote a new user gets. One of this name that DriveSync did not make
// (another type, another client) is never taken or touched; DriveSync's own
// is reused, signed in again when its token is dead, and made again when it
// has no token at all.
inline constexpr char kNewRemoteName[] = "drive-sync";

// "gdrive:" and "gdrive:sub/dir" give "gdrive".
QString remoteName(const QString &remote);
// The arguments after "rclone" that create the remote and open the browser;
// page, when given, is the file rclone shows when the browser comes back.
QStringList createRemoteArguments(const QString &name, const OAuthClient &client, const QString &page = QString());
// The arguments after "rclone" that sign an existing remote in again.
QStringList refreshTokenArguments(const QString &name, const QString &page = QString());

// The page rclone shows when Google sends the browser back: the template
// compiled in (signin-page.html), its text translated by the installed
// translator and HTML-escaped, braces included, so no translation can add a
// Go template action; the logo inline; language as its lang attribute.
// Empty when the resources are missing.
QByteArray signInPage(const QString &language);

struct SignInTools {
    QString rclone;
    // How long the browser may take. The window stops the command sooner when
    // the user cancels; this bounds it when the window died without doing so.
    // A pending identity hold counts on it (kSignInTimeoutMs, identity.h).
    int timeoutMs = kSignInTimeoutMs;
    // How long a sign-in again waits for the account's identity.lock.
    int identityLockWaitMs = kSignInIdentityLockWaitMs;
    // The client a new remote signs in with; tests pass a fake one so the
    // shipped values never reach a fake rclone's call log.
    std::optional<OAuthClient> client;
    // The language of the page rclone shows after Google, the one the
    // installed translator follows.
    QString language = "en";
    // At most limit bytes of stdin, up to its end: "signin --new
    // --own-client" reads the user's client there, never in argv. main reads
    // the real stdin; tests hand over bytes. Never called otherwise.
    std::function<QByteArray(qint64 limit)> readStdin{};

    static SignInTools defaults();
};

// "drive-sync signin [--json]" and "drive-sync signin --abandon [--json]".
// --abandon deletes the kNewRemoteName remote only when no DriveSync config
// exists and the section is DriveSync's own (type drive, the shipped client
// id) with no token: what a sign-in cut short leaves. With --json, rclone's
// local sign-in address comes first as {"link": url}, the answer last, and a
// refusal over a remote DriveSync did not make says {"reason":
// "remoteExists"}. SIGTERM and SIGINT stop rclone alone, and the command
// then removes the half-made remote itself.
// Signing in again on an account in accounts mode (one with a record path)
// checks the Google account the browser returned (spec 12, "Identity"): a
// remote with no identity is refused before anything is held; the account's
// identity.lock is waited for (identityLockWaitMs); a pending hold with this
// pid exists before the token is read and the browser opens, and a run of
// the account refuses ({"reason": "busy"}); the token is compared in memory
// before and after the flow. A sign-in that changed nothing leaves the hold
// as it was before; otherwise the My Drive root id is read and stored when
// none was, the hold lifted when it matches, and the account held as
// otherAccount or unchecked ({"reason"} the same) when it does not or
// cannot be read. Legacy mode signs in again as before, with no check.
// "drive-sync signin --new --own-client [--json]" (step 5.3) makes the first
// account, account1, with the user's own client read from stdin
// (ownclient.h): accounts mode only, refused while any account is listed,
// past the machine guard. Under the takeover lock and the new account's
// identity.lock it removes an unfinished add of account1 (only one, and
// only when its config folder holds nothing else), makes
// accounts/account1/ 0700, writes account.json (madeByDriveSync, client
// "own", remote drive-sync-account1, its own rclone.conf) and then that
// rclone.conf with the client and no token, before any rclone call. With
// --json {"account": "account1"} comes first. Then rclone's browser flow on
// that section ("config update ... config_refresh_token true" plus the
// page, every call with that --config), and the My Drive root id is read
// (the listing is the token's check) and stored. Any failure, a SIGTERM
// included, removes the unfinished add by the paths the resolver computes,
// never one a record names, and never touches rclone's shared file.
// "drive-sync signin --abandon --account <id>" removes an unfinished add of
// that id, and refuses one that has a config.json.
int runSignInCommand(const QStringList &arguments, const BackendPaths &paths, const SignInTools &tools, QTextStream &out,
                     QTextStream &err);
