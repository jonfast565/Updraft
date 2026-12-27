#include "updraft/fleet_ui/PushController.h"

#include "updraft/base/Json.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/Rights.h"
#include "updraft/fleet_ui/PushPlanner.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/qt_convert/QtBytes.h"

#include <algorithm>

namespace updraft::fleet_ui
{

std::optional<fleet::Command> PushController::stamp(QtFleetClient* client, fleet::Command c,
                                                    const std::string& publicKey, std::string* why)
{
    const auto& fleet = keys::KnownFleet::shared();
    const Trust trust = fleet.trust();

    if (!trust.file())
    {
        *why = fleet.root() ? "The fleet has no trust file yet." : "Choose the root certificate in Settings first.";
        return std::nullopt;
    }

    *why = fleet::Rights::approvalProblem(trust, c.action, fleet::KeyFingerprint::of(publicKey), c.needsTwo,
                                          c.unusuallyLong());
    if (!why->empty())
    {
        return std::nullopt;
    }

    c.account = fleet.holder(publicKey)->id;

    const qint64 own = PushPlanner::highestSerial(client->commands(), c.account);
    if (c.serial <= own || c.serial > fleet::CommandVerifier::highestAllowedSerial(base::Time::now()))
    {
        c.serial = std::max<qint64>(
            own + 1, std::chrono::duration_cast<std::chrono::seconds>(base::Time::now().time_since_epoch()).count());
    }

    return c;
}

void PushController::send(QtFleetClient* client, const fleet::Command& given, const keys::KeyRef& which, Done done)
{
    const auto key = keys::ApprovalKey::load(which);

    if (!key.ok())
    {
        done(false, QString::fromStdString(key.error));
        return;
    }

    std::string why;
    const auto stamped = stamp(client, given, keys::ApprovalKey::publicKeyOf(key.key), &why);

    if (!stamped)
    {
        done(false, QString::fromStdString(why));
        return;
    }

    const fleet::Command& command = *stamped;

    if (command.needsTwo)
    {
        sendFirst(client, command, key.key, std::move(done));
        return;
    }

    const QByteArray envelope = QtBytes::fromStd(fleet::CommandSigner::sign(command, key.key));

    if (envelope.isEmpty())
    {
        done(false, QStringLiteral("Couldn't approve the command with that key."));
        return;
    }

    client->request("POST", QStringLiteral("/admin/commands"), envelope,
                    [done, client](int status, const QJsonObject& body)
                    {
                        if (status == 200)
                        {
                            client->refresh();
                            done(true, QStringLiteral("Sent. Machines pick it up at their next report."));
                            return;
                        }

                        const QString why = body.value(u"message").toString();
                        done(false, status == 0     ? QStringLiteral("Can't reach the fleet server.")
                                    : why.isEmpty() ? QStringLiteral("The server refused it (%1).").arg(status)
                                                    : QStringLiteral("The server refused it: %1").arg(why));
                    });
}

void PushController::sendFirst(QtFleetClient* client, const fleet::Command& command, const std::string& secretKey,
                               Done done)
{
    const std::string envelope = fleet::CommandSigner::approveFirst(command, secretKey);

    if (envelope.empty())
    {
        done(false, QStringLiteral("Couldn't approve the command with that key."));
        return;
    }

    const base::Json body = base::Json().set("envelope", base::Json::parse(envelope).value_or(base::Json()));
    client->request(
        "POST", QStringLiteral("/admin/pending"), QByteArray::fromStdString(body.dump()),
        [done, client](int status, const QJsonObject& answer)
        {
            if (status == 200)
            {
                client->refresh();
                done(true,
                     QStringLiteral(
                         "Approved first. It waits for a second person's approval; no machine gets it before that."));
                return;
            }

            const QString why = answer.value(u"message").toString();
            done(false, status == 0 ? QStringLiteral("Can't reach the fleet server.")
                                    : QStringLiteral("The server refused it: %1").arg(why));
        });
}

} // namespace updraft::fleet_ui
