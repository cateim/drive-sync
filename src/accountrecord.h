#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <optional>

#include "backend.h"
#include "oauthclient.h"

// The account record (spec 12, "What an account is"):
// <configRoot>/accounts/<id>/account.json, which says which rclone remote an
// account syncs with, which rclone.conf holds it, who made it and, once
// stored, the My Drive root id that tells one Google account from another.
// It exists in accounts mode only (BackendPaths::accountRecord is empty in
// legacy mode, where nothing of it is ever written). It never holds a client
// id, a client secret or a token: those stay in rclone's own config file.
struct AccountRecord {
    int version = 1;
    QString remote;        // the section's name in rclone's config ("drive-sync", "gdrive")
    QString rcloneConfig;  // the --config file of the config's flags; empty for rclone's default file
    bool madeByDriveSync = false;
    // "shipped": DriveSync made the remote (kNewRemoteName) with this
    // build's compiled-in client.
    // "own": DriveSync wrote the section with the user's own client.
    // "other": a remote DriveSync did not make, whatever its client.
    QString client;
    QString driveRootId;  // empty until stored; never printed
};

// A missing or unreadable file, another version, or a field of the wrong
// type or value: no record, and error says which.
std::optional<AccountRecord> readAccountRecord(const QString &path, QString *error);
// Indented JSON with exactly the six keys, through QSaveFile. The folder must
// exist already: it is the account's config folder, made by whoever made the
// account, so this never creates accounts/ on a machine in legacy mode.
bool writeAccountRecord(const QString &path, const AccountRecord &record, QString *error);

// What a section of "rclone config dump" says about its remote: made by
// DriveSync (named kNewRemoteName, Google Drive with the shipped client's id)
// or not; the same id under any other name is "other". It never gives
// "own", which only the sign-in that writes the user's client does.
AccountRecord classifyRemote(const QJsonObject &section, const QString &remote, const QString &rcloneConfig,
                             const std::optional<OAuthClient> &shipped);

// The rclone.conf the config's flags name with "--config <file>" or
// "--config=<file>"; empty when they name none and rclone reads its default
// file. The same rule as the sign-in's configFlags. Only this pair reaches
// the record's and the identity's rclone calls, never the bisync flags.
QString rcloneConfigFile(const QStringList &flags);

// Every remote of one rclone.conf, from "rclone config dump" plus
// configFlags ("--config <file>", or none for rclone's default file), with
// stdin on /dev/null (an encrypted config would otherwise wait for its
// password). The output stays in memory: it holds every remote's client and
// token. Returns why it failed, as a fixed text, never rclone's stderr, which
// can quote the file; or empty.
QString dumpRcloneSections(const QString &rclone, const QStringList &configFlags, int timeoutMs, QJsonObject *sections);

struct RecordTools {
    QString rclone;
    // This build's client, for "shipped"; tests pass a made-up one.
    std::optional<OAuthClient> shipped;
    int dumpTimeoutMs = 15000;
};

// Makes sure the account has a record. Paths with no accountRecord (legacy
// mode, paths built by hand) return at once and write nothing. A record that
// exists is kept as it is, and one that cannot be read is an error, never
// replaced: it may hold the stored root id. Otherwise the config's remote is
// classified from "rclone config dump" with the config's --config (read in
// memory, no lock held), and the record is written under AccountWriteLock
// unless another writer made one meanwhile. Returns why nothing was written,
// or empty.
QString ensureAccountRecord(const BackendPaths &paths, const RecordTools &tools);
