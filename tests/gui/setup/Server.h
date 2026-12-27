// +--------------------------------------------------------------------------------------------------+
// | File:        Server.h                                                                            |
// | Description: The real server executable on a free port.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TestFleet.h"

#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <QByteArray>
#include <QString>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

// The real server executable on a free port.
class Server
{
    static inline const QString kToken = QStringLiteral("test-admin-token");

public:
    bool start(const QString& dir, QString* why);

    void stop()
    {
        m_proc.kill();
        m_proc.waitForFinished(5000);
    }

    QString url() const { return QStringLiteral("http://127.0.0.1:%1/v1/activate").arg(port); }

    // The admin API: {status, body}.
    QPair<int, QJsonObject> admin(const QByteArray& method, const QString& path, const QJsonObject& body = {},
                                  const QString& token = kToken);

    bool addKey(const QJsonObject& k) { return admin("POST", "/admin/keys", k).first == 201; }

    bool fault(const QString& mode, int ms = 0, int count = -1)
    {
        return admin("POST", "/admin/fault", { { "mode", mode }, { "ms", ms }, { "count", count } }).first == 200;
    }

    test::TestFleet fleet;
    QString root;         // the root certificate built into its installers
    std::string releases; // the key that signs packages

    // Such an installer takes only signed packages.
    bool package(const QByteArray& script, const QString& path, std::string* why) const;

    int port = 0;

private:
    QProcess m_proc;
};
