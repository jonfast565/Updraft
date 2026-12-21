#include "updraft/fleet_ui/PushController.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/publish/SigningKey.h"

namespace updraft::fleet_ui {

void PushController::send(QtFleetClient *client, const fleet::Command &command, const QString &keyFile, Done done)
{
    const auto key = publish::SigningKey::load(keyFile.toStdString());
    if (!key.ok()) { done(false, QString::fromStdString(key.error)); return; }
    if (command.cosign) { sendFirst(client, command, key.key, std::move(done)); return; }
    const QByteArray envelope = QtBytes::fromStd(fleet::CommandSigner::sign(command, key.key));
    if (envelope.isEmpty()) { done(false, QStringLiteral("Couldn't sign the command with that key.")); return; }
    client->request("POST", QStringLiteral("/admin/commands"), envelope, [done, client](int status, const QJsonObject &body) {
        if (status == 200) { client->refresh(); done(true, QStringLiteral("Sent. Machines pick it up at their next report.")); return; }
        const QString why = body.value(u"message").toString();
        done(false, status == 0 ? QStringLiteral("Can't reach the fleet server.") : why.isEmpty() ? QStringLiteral("The server refused it (%1).").arg(status) : QStringLiteral("The server refused it: %1").arg(why));
    });
}

void PushController::sendFirst(QtFleetClient *client, const fleet::Command &command, const std::string &secretKey, Done done)
{
    const std::string envelope = fleet::CommandSigner::signFirst(command, secretKey);
    if (envelope.empty()) { done(false, QStringLiteral("Couldn't sign the command with that key.")); return; }
    base::Json body;
    body.set("envelope", base::Json::parse(envelope).value_or(base::Json())).set("public_key", base::Crypto::toBase64(fleet::CommandSigner::publicKeyOf(secretKey)));
    client->request("POST", QStringLiteral("/admin/pending"), QByteArray::fromStdString(body.dump()), [done, client](int status, const QJsonObject &answer) {
        if (status == 200) { client->refresh(); done(true, QStringLiteral("Signed first. It waits for a second person's signature; no machine gets it before that.")); return; }
        const QString why = answer.value(u"message").toString();
        done(false, status == 0     ? QStringLiteral("Can't reach the fleet server.")
                    : status == 404 ? QStringLiteral("This fleet server is too old to hold a command for a second signature: update it first.")
                                    : QStringLiteral("The server refused it: %1").arg(why));
    });
}

} // namespace updraft::fleet_ui
