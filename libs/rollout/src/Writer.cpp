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
    base::Json a = base::Json::Array{};

    for (const std::string& s : items)
    {
        a.push(s);
    }

    return a;
}

base::Json Writer::change(const Plan& p)
{
    base::Json o;

    if (p.version)
    {
        return o.set("type", "version")
            .set("product", p.version->product)
            .set("version", p.version->version)
            .set("channel", p.version->channel)
            .set("policy_file", p.version->policyFile);
    }

    o.set("type", "command");

    if (!p.command)
    {
        return o;
    }

    fleet::Command c = p.command->command;
    c.allMachines = true;

    const base::Json wire = base::Json::parse(fleet::CommandCodec::encode(c)).value_or(base::Json());
    for (const char* key : { "action", "script", "packages" })
    {
        if (wire.contains(key))
        {
            o.set(key, wire[key]);
        }
    }

    return o.set("valid_for_minutes", p.command->validForMinutes);
}

base::Json Writer::ring(const Ring& r)
{
    base::Json o;

    if (r.target.groups.empty())
    {
        o.set("percent", r.target.percent);
    }
    else
    {
        o.set("host_groups", list(r.target.groups));
    }

    return o.set("soak_minutes", r.soakMinutes)
        .set("max_failure_percent", r.guard.maxFailurePercent)
        .set("min_results", r.guard.minResults);
}

base::Json Writer::record(const ApprovedRing& r, bool version)
{
    base::Json o;
    o.set("at", base::Time::toIso(r.at));

    if (version)
    {
        o.set("mark", r.mark).set("policy_serial", r.policySerial);
    }
    else
    {
        o.set("sends", sends(r));
    }

    if (!r.override)
    {
        return o;
    }

    base::Json accepted = base::Json::Array{};

    for (int n : r.override->acceptedFailures)
    {
        accepted.push(n);
    }

    return o.set("override", base::Json()
                                 .set("reason", r.override->reason)
                                 .set("phase", r.override->phase)
                                 .set("accepted_failures", std::move(accepted)));
}

base::Json Writer::sends(const ApprovedRing& r)
{
    base::Json a = base::Json::Array{};

    for (const Send& s : r.sends)
    {
        a.push(base::Json().set("command", s.command).set("machines", list(s.machines)).set("confirmed", s.confirmed));
    }

    return a;
}

} // namespace updraft::rollout
