#include "accountrecord.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>

#include "accounts.h"
#include "signin.h"  // kNewRemoteName only: nothing of signin.cpp is called, so the harness still links
#include "syncconfig.h"

namespace {

constexpr int kRecordVersion = 1;

bool fail(QString *error, const QString &message) {
    if (error)
        *error = message;
    return false;
}

bool knownClient(const QString &client) { return client == "shipped" || client == "own" || client == "other"; }

// The record already there, as ensureAccountRecord answers for it: kept
// when it reads, an error when it does not.
QString existingRecord(const QString &path) {
    QString error;
    return readAccountRecord(path, &error) ? QString() : error;
}

}  // namespace

QString rcloneConfigFile(const QStringList &flags) {
    for (qsizetype i = 0; i < flags.size(); ++i) {
        if (flags.at(i) == "--config" && i + 1 < flags.size())
            return flags.at(i + 1);
        if (flags.at(i).startsWith("--config="))
            return flags.at(i).mid(9);
    }
    return QString();
}

QString dumpRcloneSections(const QString &rclone, const QStringList &configFlags, int timeoutMs, QJsonObject *sections) {
    if (rclone.isEmpty())
        return "rclone was not found on PATH";
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.start(rclone, QStringList{"config", "dump"} + configFlags);
    if (!process.waitForStarted(timeoutMs))
        return "rclone did not start";
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(1000);
        return QString("rclone config dump did not answer within %1 s").arg(timeoutMs / 1000.0, 0, 'g', 3);
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return QString("rclone config dump failed with exit code %1").arg(process.exitCode());
    const QJsonDocument document = QJsonDocument::fromJson(process.readAllStandardOutput());
    if (!document.isObject())
        return "rclone config dump did not print a JSON object";
    *sections = document.object();
    return QString();
}

std::optional<AccountRecord> readAccountRecord(const QString &path, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        fail(error, QString("cannot read %1").arg(path));
        return std::nullopt;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (!document.isObject()) {
        fail(error, QString("%1 is not a JSON object: %2").arg(path, parseError.errorString()));
        return std::nullopt;
    }
    const QJsonObject object = document.object();
    if (object.value("version").toInt() != kRecordVersion) {
        fail(error, QString("%1 has version %2, expected %3")
                        .arg(path, object.value("version").toVariant().toString())
                        .arg(kRecordVersion));
        return std::nullopt;
    }
    // Every key is required with its type: a record is written whole, so one
    // with a key missing was not written by DriveSync.
    for (const char *key : {"remote", "rcloneConfig", "client", "driveRootId"}) {
        if (!object.value(key).isString()) {
            fail(error, QString("%1 has no %2").arg(path, key));
            return std::nullopt;
        }
    }
    if (!object.value("madeByDriveSync").isBool()) {
        fail(error, QString("%1 has no madeByDriveSync").arg(path));
        return std::nullopt;
    }
    AccountRecord record;
    record.remote = object.value("remote").toString();
    record.rcloneConfig = object.value("rcloneConfig").toString();
    record.madeByDriveSync = object.value("madeByDriveSync").toBool();
    record.client = object.value("client").toString();
    record.driveRootId = object.value("driveRootId").toString();
    if (record.remote.isEmpty()) {
        fail(error, QString("%1 has no remote").arg(path));
        return std::nullopt;
    }
    if (!knownClient(record.client)) {
        fail(error, QString("%1 has an unknown client %2").arg(path, record.client));
        return std::nullopt;
    }
    return record;
}

bool writeAccountRecord(const QString &path, const AccountRecord &record, QString *error) {
    // Never a record that readAccountRecord would refuse.
    if (record.remote.isEmpty())
        return fail(error, QString("the record for %1 names no remote").arg(path));
    if (!knownClient(record.client))
        return fail(error, QString("the record for %1 has an unknown client %2").arg(path, record.client));
    const QJsonObject object{{"version", kRecordVersion},
                             {"remote", record.remote},
                             {"rcloneConfig", record.rcloneConfig},
                             {"madeByDriveSync", record.madeByDriveSync},
                             {"client", record.client},
                             {"driveRootId", record.driveRootId}};
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return fail(error, QString("cannot write %1").arg(path));
    file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
    if (!file.commit())
        return fail(error, QString("cannot write %1").arg(path));
    return true;
}

AccountRecord classifyRemote(const QJsonObject &section, const QString &remote, const QString &rcloneConfig,
                             const std::optional<OAuthClient> &shipped) {
    AccountRecord record;
    record.remote = remote;
    record.rcloneConfig = rcloneConfig;
    // DriveSync's own remote: Google Drive with this build's client, under
    // the name signin's create path gives it. The client alone is not
    // enough: the same id under another name (a takeover's gdrive:) was
    // copied or made by hand, and a record that says DriveSync made it would
    // let a later disconnect remove the user's own remote. The record is
    // never classified again, so a wrong "true" here would stay for good.
    record.madeByDriveSync = shipped && remote == QLatin1String(kNewRemoteName)
                             && section.value("type").toString() == "drive"
                             && section.value("client_id").toString() == shipped->id;
    // "shipped" only with madeByDriveSync: the spec keeps "other" for every
    // remote DriveSync did not make, whatever client it carries.
    record.client = record.madeByDriveSync ? "shipped" : "other";
    return record;
}

QString ensureAccountRecord(const BackendPaths &paths, const RecordTools &tools) {
    if (paths.accountRecord.isEmpty())
        return QString();
    // Whatever a record says, it stays: one that does not read is never
    // replaced, since it may hold the stored root id, and a record without
    // it would take the next sign-in's Google account as the right one.
    if (QFileInfo::exists(paths.accountRecord))
        return existingRecord(paths.accountRecord);
    QString error;
    const auto config = loadSyncConfig(paths.config, &error);
    if (!config)
        return QString("cannot tell which remote the account syncs with: %1").arg(error);
    const QString remote = config->remote.section(':', 0, 0);
    const QString rcloneConfig = rcloneConfigFile(config->rcloneFlags);
    // rclone runs with no lock held: writers never hold one across it.
    QJsonObject sections;
    const QStringList flags = rcloneConfig.isEmpty() ? QStringList() : QStringList{"--config", rcloneConfig};
    if (const QString dumpError = dumpRcloneSections(tools.rclone, flags, tools.dumpTimeoutMs, &sections);
        !dumpError.isEmpty())
        return dumpError;
    const AccountRecord record = classifyRemote(sections.value(remote).toObject(), remote, rcloneConfig, tools.shipped);
    const AccountWriteLock lock(paths);
    if (!lock.refusal().isEmpty())
        return lock.refusal();
    if (lock.stale())
        return "the account's folders moved while DriveSync waited for them; try again";
    // Another writer (a sign-in, the first read) may have made it meanwhile.
    if (QFileInfo::exists(paths.accountRecord))
        return existingRecord(paths.accountRecord);
    return writeAccountRecord(paths.accountRecord, record, &error) ? QString() : error;
}
