#include "ownclient.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <cerrno>
#include <sys/stat.h>

namespace {

constexpr char kGiveTheClient[] =
    "give {\"clientId\": ..., \"clientSecret\": ...} or the file Google downloads for a Desktop app client";
constexpr char kIdRefusal[] =
    "the client id is not a Google OAuth client id (<digits>-<letters and digits>.apps.googleusercontent.com)";
constexpr char kSecretRefusal[] = "the client secret is empty, longer than 256 characters, or has characters other "
                                  "than letters, digits, - and _";

// Whole-string patterns: \A and \z, since a "$" alone would let a line break
// at the end through, and that line break would end the INI line.
const QRegularExpression &idPattern() {
    static const QRegularExpression pattern(
        QRegularExpression::anchoredPattern(R"([0-9]+-[a-z0-9]+\.apps\.googleusercontent\.com)"));
    return pattern;
}

const QRegularExpression &secretPattern() {
    static const QRegularExpression pattern(QRegularExpression::anchoredPattern(R"([A-Za-z0-9_-]{1,256})"));
    return pattern;
}

// The section's name goes between brackets on a line of its own.
const QRegularExpression &remotePattern() {
    static const QRegularExpression pattern(QRegularExpression::anchoredPattern(R"([A-Za-z0-9_-]+)"));
    return pattern;
}

// Why client cannot be written as INI lines, or empty.
QString clientRefusal(const OAuthClient &client) {
    if (!idPattern().match(client.id).hasMatch())
        return kIdRefusal;
    if (!secretPattern().match(client.secret).hasMatch())
        return kSecretRefusal;
    return QString();
}

std::optional<OAuthClient> refuse(QString *error, const QString &why) {
    if (error)
        *error = why;
    return std::nullopt;
}

}  // namespace

// The mode is given at mkdir, so no moment exists when others could enter.
QString makePrivateFolder(const QString &folder) {
    const QByteArray path = QFile::encodeName(folder);
    if (::mkdir(path.constData(), 0700) != 0 && errno != EEXIST)
        return QString("cannot make %1").arg(folder);
    struct stat info {};
    if (::lstat(path.constData(), &info) != 0 || !S_ISDIR(info.st_mode))
        return QString("%1 is not a folder").arg(folder);
    if (::chmod(path.constData(), 0700) != 0)
        return QString("cannot make %1 private").arg(folder);
    return QString();
}

std::optional<OAuthClient> parseOwnClient(const QByteArray &input, QString *error) {
    // Refused before it is parsed: nothing that large is a client.
    if (input.size() > kOwnClientMaxBytes)
        return refuse(error, "the client is more than 64 KiB, so DriveSync did not read it");
    const QJsonDocument document = QJsonDocument::fromJson(input);
    if (!document.isObject())
        return refuse(error, QString("the client is not a JSON object: ") + kGiveTheClient);
    const QJsonObject object = document.object();
    if (object.contains("web"))
        return refuse(error, "this is a Web application client; create one of type Desktop app");
    const bool installed = object.contains("installed");
    const bool fields = object.contains("clientId") || object.contains("clientSecret");
    if (installed && fields)
        return refuse(error, "the client is given twice, as installed and as clientId; give one");
    const QJsonObject source = installed ? object.value("installed").toObject() : object;
    const QJsonValue id = source.value(installed ? "client_id" : "clientId");
    const QJsonValue secret = source.value(installed ? "client_secret" : "clientSecret");
    if (!id.isString() || !secret.isString())
        return refuse(error, QString("no client in what was given: ") + kGiveTheClient);
    const OAuthClient client{id.toString(), secret.toString()};
    if (const QString why = clientRefusal(client); !why.isEmpty())
        return refuse(error, why);
    return client;
}

QString writeOwnClientConfig(const QString &file, const QString &remoteName, const OAuthClient &client) {
    if (!remotePattern().match(remoteName).hasMatch())
        return QString("the remote name %1 cannot be written").arg(remoteName);
    // Checked again here, where the lines are written: a value with a line
    // break would add a key of its own to the section.
    if (const QString why = clientRefusal(client); !why.isEmpty())
        return why;
    if (const QString why = makePrivateFolder(QFileInfo(file).path()); !why.isEmpty())
        return why;
    QFile out(file);
    // NewOnly with owner read and write: the file is 0600 from the moment it
    // exists, and one already there (a token, or another's file) is kept.
    if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly, QFileDevice::ReadOwner | QFileDevice::WriteOwner))
        return QString("cannot write %1: %2").arg(file, out.errorString());
    const QByteArray text = QString("[%1]\ntype = drive\nclient_id = %2\nclient_secret = %3\nscope = drive\n")
                                .arg(remoteName, client.id, client.secret)
                                .toUtf8();
    if (out.write(text) != text.size() || !out.flush()) {
        const QString why = out.errorString();
        out.close();
        QFile::remove(file);
        return QString("cannot write %1: %2").arg(file, why);
    }
    out.close();
    return QString();
}
