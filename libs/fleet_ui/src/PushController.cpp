#include "updraft/fleet_ui/PushController.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/publish/SigningKey.h"

namespace updraft::fleet_ui {

void PushController::send(fleet_client::FleetClient *client, const fleet::Command &command, const QString &keyFile, Done done)
{
    const auto key = publish::SigningKey::load(keyFile.toStdString());
    if (!key.ok()) { done(false, QString::fromStdString(key.error)); return; }
    const QByteArray envelope = QtBytes::fromStd(fleet::CommandSigner::sign(command, key.key));
    if (envelope.isEmpty()) { done(false, QStringLiteral("Couldn't sign the command with that key.")); return; }
    client->request("POST", QStringLiteral("/admin/commands"), envelope, [done, client](int status, const QJsonObject &body) {
        if (status == 200) { client->refresh(); done(true, QStringLiteral("Sent. Machines pick it up at their next report.")); return; }
        const QString why = body.value(u"message").toString();
        done(false, status == 0 ? QStringLiteral("Can't reach the fleet server.") : why.isEmpty() ? QStringLiteral("The server refused it (%1).").arg(status) : QStringLiteral("The server refused it: %1").arg(why));
    });
}

} // namespace updraft::fleet_ui
