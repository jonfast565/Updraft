#include "Server.h"

#include "../support/QtCustomPageSupport.h"
#include "support/TestUtil.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/package/PackageSignature.h"

#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <QObject>
#include <QUrl>
#include <QtQml/qqmlregistration.h>
#include <QEventLoop>
#include <QNetworkRequest>

using namespace updraft;

bool Server::start(const QString& dir, QString* why)
{
    // a service account that may answer for activations, and what the installers and the server know of the fleet
    const std::string secret = fleet.service("licences", { Right::kActivation });
    const std::string at = dir.toStdString();

    releases = fleet.person("pat", { Right::kRelease });

    const std::pair<const char*, std::string> files[] =
    {
        {
            "/signing.key",
            updraft::base::Crypto::toBase64(secret)
        },
        {
            "/root.pem",
            fleet.root.front().pem()
        },
        {
            "/trust.json",
            fleet.json()
        },
        {
            "/trust.json.sig",
            fleet.sig()
        }
    };

    for (const auto& [name, text] : files)
    {
        REQUIRE(updraft::base::Fs::writeFileAtomic(at + name, text));
    }

    root = dir + "/root.pem";
    m_proc.setProcessChannelMode(QProcess::SeparateChannels);
    m_proc.start(ACTIVATION_SERVER_EXE,
                 {
                     "--port", "0", "--admin-token-file",
                     QString::fromStdString(::updraft::test::tokenFile(QString(kToken).toStdString())),
                     "--approval-key", dir + "/signing.key", "--trust", dir + "/trust.json", "--root", root, "--data",
                     dir + "/licenses.json"
                 });

    if (!m_proc.waitForStarted(10000))
    {
        *why = "server did not start";

        return false;
    }

    QByteArray line;

    for (int i = 0; i < 100 && !line.contains('\n'); ++i)
    {
        m_proc.waitForReadyRead(100);
        line += m_proc.readAllStandardOutput();
    }

    const qsizetype colon = line.lastIndexOf(':');

    port = line.mid(colon + 1).trimmed().toInt();

    if (!line.startsWith("listening on http://127.0.0.1:") || port <= 0)
    {
        *why = "unexpected first line: " + line + m_proc.readAllStandardError();

        return false;
    }

    return true;
}

QPair<int, QJsonObject> Server::admin(const QByteArray& method, const QString& path, const QJsonObject& body,
                                      const QString& token)
{
    QNetworkAccessManager nam;
    QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1%2").arg(port).arg(path)));

    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    if (!token.isEmpty())
    {
        req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
    }

    QNetworkReply* reply = nam.sendCustomRequest(
        req, method, method == "GET" || method == "DELETE" ? QByteArray() : QJsonDocument(body).toJson());
    QEventLoop loop;

    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QJsonObject document = QJsonDocument::fromJson(reply->readAll()).object();

    reply->deleteLater();
    return { status, document };
}

bool Server::package(const QByteArray& script, const QString& path, std::string* why) const
{
    if (!buildScriptPackage(script, path, why))
    {
        return false;
    }

    const std::string at = path.toStdString();
    const std::string bytes = base::Fs::readFile(at, 64 << 20).value_or("");

    return base::Fs::writeFileAtomic(at + ".sig",
                                     pkg::PackageSignature::sign(base::Crypto::sha256Hex(bytes),
                                                                 std::int64_t(bytes.size()), releases, fleet.carried()),
                                     why);
}
