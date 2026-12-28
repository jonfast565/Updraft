#include "Writer.h"

#include "updraft/base/Json.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/rollout/ApprovedRing.h"
#include "updraft/rollout/Plan.h"
#include "updraft/rollout/Ring.h"
#include "updraft/rollout/Send.h"

#include <cctype>

namespace updraft::rollout
{

base::Json Writer::list(const std::vector<std::string>& items)
{
    base::Json array = base::Json::Array{};

    for (const std::string& s : items)
    {
        array.push(s);
    }

    return array;
}

base::Json Writer::change(const Plan& p)
{
    base::Json json;

    if (p.version)
    {
        return json.set("type", "version")
            .set("product", p.version->product)
            .set("version", p.version->version)
            .set("channel", p.version->channel)
            .set("policy_file", p.version->policyFile);
    }

    json.set("type", "command");

    if (!p.command)
    {
        return json;
    }

    fleet::Command command = p.command->command;
    command.allMachines = true;

    const base::Json wire = base::Json::parse(fleet::CommandCodec::encode(command)).value_or(base::Json());
    for (const char* key : { "action", "script", "packages" })
    {
        if (wire.contains(key))
        {
            json.set(key, wire[key]);
        }
    }

    return json.set("valid_for_minutes", p.command->validForMinutes);
}

base::Json Writer::ring(const Ring& r)
{
    base::Json json;

    if (r.target.groups.empty())
    {
        json.set("percent", r.target.percent);
    }
    else
    {
        json.set("host_groups", list(r.target.groups));
    }

    return json.set("soak_minutes", r.soakMinutes)
        .set("max_failure_percent", r.guard.maxFailurePercent)
        .set("min_results", r.guard.minResults);
}

base::Json Writer::record(const ApprovedRing& r, bool version)
{
    base::Json json;

    json.set("at", base::Time::toIso(r.at));

    if (version)
    {
        json.set("mark", r.mark).set("policy_serial", r.policySerial);
    }
    else
    {
        json.set("sends", sends(r));
    }

    if (!r.override)
    {
        return json;
    }

    base::Json accepted = base::Json::Array{};

    for (int n : r.override->acceptedFailures)
    {
        accepted.push(n);
    }

    return json.set("override", base::Json()
                                    .set("reason", r.override->reason)
                                    .set("phase", r.override->phase)
                                    .set("accepted_failures", std::move(accepted)));
}

base::Json Writer::sends(const ApprovedRing& r)
{
    base::Json array = base::Json::Array{};

    for (const Send& s : r.sends)
    {
        array.push(
            base::Json().set("command", s.command).set("machines", list(s.machines)).set("confirmed", s.confirmed));
    }

    return array;
}

} // namespace updraft::rollout
