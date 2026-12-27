// +--------------------------------------------------------------------------------------------------+
// | File:        RolloutPlansWorld.h                                                                 |
// | Description: One fleet server, its machines, a signing key and a folder for plans and the        |
// |              policy.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../../apps/updraft-fleet-server/FleetServer.h"
#include "../support/Me.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"

#include <QDir>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSettings>
#include <QTemporaryDir>
#include <QString>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

// One fleet server, its machines, a signing key and a folder for plans and the policy.
struct RolloutPlansWorld
{
    std::unique_ptr<FleetServer> server;
    QNetworkAccessManager nam;
    QTemporaryDir dir;
    const test::Me me;
    const base::Crypto::KeyPair& keys = me.who.pair;

    RolloutPlansWorld();

    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server->port())); }

    QString keyFile() const { return dir.filePath("publisher.key"); }

    QString plans() const { return dir.filePath("plans"); }

    std::string policyFile() const { return dir.filePath("channels.json").toStdString(); }

    static std::string machine(int i) { return "00000000000000" + std::to_string(10 + i); }

    void post(base::Json entry);

    void state(int i, const std::string& version);

    void installed(int i, const std::string& outcome);

    void result(int i, const std::string& command, const std::string& outcome);
};
