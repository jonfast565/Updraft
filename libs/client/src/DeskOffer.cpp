#include "updraft/client/DeskOffer.h"

#include "updraft/client/DeskTrust.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandVerifier.h"

#include <algorithm>

namespace updraft::client
{

using base::Json;
using fleet::CommandAction;

std::optional<DeskOffer> DeskOffer::read(const Json& sent, bool system, base::TimePoint now, std::string* why)
{
    const auto refuse = [why](std::string text)
    {
        *why = std::move(text);

        return std::nullopt;
    };

    DeskOffer offer;
    offer.trust = system ? DeskTrust::System : DeskTrust::OwnAccount;

    fleet::CommandContext ctx;
    ctx.machineId = offer.machineId = sent["machine"].asString();
    ctx.now = now;

    for (const Json& g : sent["host_groups"].array())
    {
        ctx.hostGroups.push_back(g.asString());
    }

    // The accounts of those who signed, as the agent found them in the trust file it checked against its root.
    auto accounts = TrustFile::parse(sent["trust"].dump(), why);

    if (!accounts)
    {
        return refuse("the agent did not say who may ask");
    }

    const auto verified =
        fleet::CommandVerifier::verify(sent["command"].asString(), Trust::given(std::move(*accounts)), ctx);

    if (!verified.command)
    {
        return refuse(verified.error);
    }

    offer.signer = verified.approvedBy.describe();
    offer.command = *verified.command;

    if (offer.command.action != CommandAction::Desktop && offer.command.action != CommandAction::Macro)
    {
        return refuse("not a desktop command");
    }

    if (offer.command.id != sent["id"].asString())
    {
        return refuse("the command is not the one offered");
    }

    offer.ask = !system || sent["ask"].asBool(true); // only the system can say that the person need not be asked
    offer.macros = sent["macros"].asBool(false);

    if (!sent["control"].asBool(false))
    {
        const std::string given = sent["why_not_control"].asString().substr(0, 40);

        offer.whyNotControl = given.empty() ? "control-off" : given;
    }

    offer.whyNotSound = sent["sound"].asBool(false) ? "" : "sound-off";
    offer.whyNotMicrophone = sent["microphone"].asBool(false) ? "" : "mic-off";
    offer.minutes = int(std::clamp<std::int64_t>(sent["minutes"].asInt(1), 1, fleet::DesktopGrant::kMaxMinutes));
    offer.hold = sent["hold"].asBool(false);
    offer.fps = int(std::clamp<std::int64_t>(sent["fps"].asInt(60), 1, 60));

    if (!offer.macro())
    {
        offer.minutes = std::min(offer.minutes, offer.command.desktop.minutes);
    }

    return offer;
}

} // namespace updraft::client
