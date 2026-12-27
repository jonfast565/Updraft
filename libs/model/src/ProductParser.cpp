#include "ProductParser.h"

#include "Parse.h"
#include "updraft/base/Json.h"
#include "updraft/model/ChannelTarget.h"
#include "updraft/model/ProductPolicy.h"

namespace updraft
{

std::optional<ProductPolicy> ProductParser::parse(const base::Json& po)
{
    ProductPolicy pp;

    if (!channels(po["channels"], &pp) || !recalled(po["recalled"], &pp) || !schedules(po["schedules"], &pp) ||
        !pins(po["pins"], &pp) || !overrides(po["platform_overrides"], &pp))
    {
        return std::nullopt;
    }

    return pp;
}

bool ProductParser::channels(const base::Json& o, ProductPolicy* pp)
{
    for (const auto& [name, co] : o.object())
    {
        const std::string at = "/" + name;
        ChannelTarget t;
        const auto v = Parse::version(co["version"]);

        if (!v)
        {
            return fail(at, "invalid version");
        }

        t.version = *v;
        t.rolloutPct = Parse::intOr(co["rollout_pct"], 100);

        if (t.rolloutPct < 0 || t.rolloutPct > 100)
        {
            return fail(at, "rollout_pct out of range");
        }

        t.forceAfterHours = Parse::intOr(co["force_after_hours"], -1);

        if (t.forceAfterHours < -1 || t.forceAfterHours > 24 * 365)
        {
            return fail(at, "force_after_hours out of range");
        }

        if (co.contains("install_at"))
        {
            t.installAt = InstallSchedule::parseTime(co["install_at"].asString());

            if (!t.installAt)
            {
                return fail(at, "install_at must be a date and time like 2026-12-20T02:00 or 2026-12-20T02:00:00Z");
            }
        }

        t.predownload = co["predownload"].asBool(false);

        if (co.contains("next") && !(t.next = Parse::version(co["next"])))
        {
            return fail(at, "invalid next");
        }

        if (co.contains("previous") && !(t.previous = Parse::version(co["previous"])))
        {
            return fail(at, "invalid previous");
        }

        pp->channels.emplace(name, t);
    }

    return true;
}

bool ProductParser::recalled(const base::Json& a, ProductPolicy* pp)
{
    for (const base::Json& r : a.array())
    {
        const auto v = Parse::version(r);

        if (!v)
        {
            return fail("", "invalid recalled version");
        }

        pp->recalled.insert(v->withoutBuild().toString());
    }

    return true;
}

bool ProductParser::schedules(const base::Json& o, ProductPolicy* pp)
{
    for (const auto& [name, so] : o.object())
    {
        if (!Parse::startsWith(name, "host-group:"))
        {
            return fail("", "schedule '" + name + "' must be named host-group:<name>");
        }

        std::string why;
        const auto s = InstallSchedule::fromJson(so, &why);

        if (!s)
        {
            return fail("/" + name, why);
        }

        pp->schedules.emplace(name, *s);
    }

    return true;
}

bool ProductParser::pins(const base::Json& o, ProductPolicy* pp)
{
    for (const auto& [name, pv] : o.object())
    {
        const auto v = Parse::version(pv);

        if (!v)
        {
            return fail("", "invalid pin '" + name + "'");
        }

        pp->pins.emplace(name, *v);
    }

    return true;
}

bool ProductParser::overrides(const base::Json& o, ProductPolicy* pp)
{
    for (const auto& [platform, chans] : o.object())
    {
        for (const auto& [channel, cv] : chans.object())
        {
            const auto v = Parse::version(cv);

            if (!v)
            {
                return fail("", "invalid override " + platform + "/" + channel);
            }

            pp->platformOverrides[platform].emplace(channel, *v);
        }
    }

    return true;
}

} // namespace updraft
