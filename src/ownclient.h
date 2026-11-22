#pragma once

#include <QByteArray>
#include <QString>
#include <optional>

#include "oauthclient.h"

// The user's own Google OAuth client (spec 12, "Which client"): Google
// blocks the shipped client for anyone but the owner of its Cloud project,
// so every new account signs in with a client of the user's own, of type
// "Desktop app". It reaches DriveSync on stdin only, never in argv, and is
// kept only in that account's own rclone.conf.

// The most DriveSync reads of it: more is refused, and not parsed.
inline constexpr qint64 kOwnClientMaxBytes = 64 * 1024;

// The client from what the user gave: {"clientId": "...", "clientSecret":
// "..."} or the file Google downloads for a Desktop app client
// ({"installed": {"client_id": "...", "client_secret": "..."}}). A "web"
// client is refused ("create one of type Desktop app"), and so is input
// over kOwnClientMaxBytes, unread. Checked strictly, since DriveSync writes
// the INI lines itself: the id matches
// ^[0-9]+-[a-z0-9]+\.apps\.googleusercontent\.com$ and the secret
// ^[A-Za-z0-9_-]{1,256}$, whole (a line break at the end too fails). error
// never quotes either value.
std::optional<OAuthClient> parseOwnClient(const QByteArray &input, QString *error);

// A folder with owner access only: made 0700 (its parent must exist), or an
// existing folder set so; a link or a file in its place is refused. The
// account's config folder is made so before its record is written, so its
// rclone.conf never sits a moment in a folder others can read.
QString makePrivateFolder(const QString &folder);

// Writes file, a new rclone.conf holding one section, [remoteName], with
// type = drive, client_id, client_secret and scope = drive, and no token:
// "rclone config update <remoteName> config_refresh_token true" then signs
// it in on this client. Private from its first byte: the folder is made
// 0700 (or set so, when it is there already) and the file is opened
// NewOnly with owner read and write only before anything is written; a file
// already there is refused, and a short write removes the file. rclone
// keeps the mode when it rewrites the file (2026-11-21). Returns why
// nothing was written, or empty; never quotes the client.
QString writeOwnClientConfig(const QString &file, const QString &remoteName, const OAuthClient &client);
