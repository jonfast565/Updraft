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

    DeskOffer o;
    o.trust = system ? DeskTrust::System : DeskTrust::OwnAccount;

    fleet::CommandContext ctx;
    ctx.machineId = o.machineId = sent["machine"].asString();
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

    const auto v = fleet::CommandVerifier::verify(sent["command"].asString(), Trust::given(std::move(*accounts)), ctx);

    if (!v.command)
    {
        return refuse(v.error);
    }

    o.signer = v.approvedBy.describe();
    o.command = *v.command;

    if (o.command.action != CommandAction::Desktop && o.command.action != CommandAction::Macro)
    {
        return refuse("not a desktop command");
    }

    if (o.command.id != sent["id"].asString())
    {
        return refuse("the command is not the one offered");
    }

    o.ask = !system || sent["ask"].asBool(true); // only the system can say that the person need not be asked
    o.macros = sent["macros"].asBool(false);
    o.minutes = int(std::clamp<std::int64_t>(sent["minutes"].asInt(1), 1, fleet::DesktopGrant::kMaxMinutes));
    o.hold = sent["hold"].asBool(false);
    o.fps = int(std::clamp<std::int64_t>(sent["fps"].asInt(60), 1, 60));

    if (!o.macro())
    {
        o.minutes = std::min(o.minutes, o.command.desktop.minutes);
    }

    return o;
}

} // namespace updraft::client
