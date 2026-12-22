#include "updraft/client/DeskTrust.h"

#include "updraft/fleet/CommandSigner.h"

#include <algorithm>

namespace updraft::client {

using base::Json;
using fleet::CommandAction;

std::optional<DeskOffer> DeskOffer::read(const Json &sent, bool system, base::TimePoint now, std::string *why)
{
    const auto refuse = [why](std::string text) { *why = std::move(text); return std::nullopt; };
    DeskOffer o;
    o.trust = system ? DeskTrust::System : DeskTrust::OwnAccount;

    fleet::CommandContext ctx;
    ctx.machineId = o.machineId = sent["machine"].asString();
    ctx.now = now;
    for (const Json &g : sent["host_groups"].array()) ctx.hostGroups.push_back(g.asString());
    fleet::CommandKeys keys;
    if (sent.contains("operators")) {
        const auto list = fleet::CommandKeys::read(sent["operators"], why);
        if (!list || list->empty()) return refuse("the list of operators' keys is not valid");   // never falls back to the one key
        keys = *list;
    }
    const std::string envelope = sent["command"].asString();
    const auto v = keys.empty() ? fleet::CommandVerifier::verify(envelope, sent["public_key"].asString(), ctx) : fleet::CommandVerifier::verify(envelope, keys, ctx);
    if (!v.command) return refuse(v.error);
    if (v.signedBy.listed && system) o.signer = v.signedBy.describe();   // else any program could have made the list
    o.command = *v.command;
    if (o.command.action != CommandAction::Desktop && o.command.action != CommandAction::Macro) return refuse("not a desktop command");
    if (o.command.id != sent["id"].asString()) return refuse("the command is not the one offered");

    o.ask = !system || sent["ask"].asBool(true);   // only the system can say that the person need not be asked
    o.macros = sent["macros"].asBool(false);
    o.minutes = int(std::clamp<std::int64_t>(sent["minutes"].asInt(1), 1, fleet::DesktopGrant::kMaxMinutes));
    o.fps = int(std::clamp<std::int64_t>(sent["fps"].asInt(60), 1, 60));
    if (!o.macro()) o.minutes = std::min(o.minutes, o.command.desktop.minutes);
    return o;
}

} // namespace updraft::client
