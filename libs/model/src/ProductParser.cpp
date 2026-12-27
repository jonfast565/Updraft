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
        ChannelTarget target;
        const auto version = Parse::version(co["version"]);

        if (!version)
        {
            return fail(at, "invalid version");
        }

        target.version = *version;
        target.rolloutPct = Parse::intOr(co["rollout_pct"], 100);

        if (target.rolloutPct < 0 || target.rolloutPct > 100)
        {
            return fail(at, "rollout_pct out of range");
        }

        target.forceAfterHours = Parse::intOr(co["force_after_hours"], -1);

        if (target.forceAfterHours < -1 || target.forceAfterHours > 24 * 365)
        {
            return fail(at, "force_after_hours out of range");
        }

        if (co.contains("install_at"))
        {
            target.installAt = InstallSchedule::parseTime(co["install_at"].asString());

            if (!target.installAt)
            {
                return fail(at, "install_at must be a date and time like 2026-12-20T02:00 or 2026-12-20T02:00:00Z");
            }
        }

        target.predownload = co["predownload"].asBool(false);

        if (co.contains("next") && !(target.next = Parse::version(co["next"])))
        {
            return fail(at, "invalid next");
        }

        if (co.contains("previous") && !(target.previous = Parse::version(co["previous"])))
        {
            return fail(at, "invalid previous");
        }

        pp->channels.emplace(name, target);
    }

    return true;
}

bool ProductParser::recalled(const base::Json& a, ProductPolicy* pp)
{
    for (const base::Json& r : a.array())
    {
        const auto version = Parse::version(r);

        if (!version)
        {
            return fail("", "invalid recalled version");
        }

        pp->recalled.insert(version->withoutBuild().toString());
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
        const auto schedule = InstallSchedule::fromJson(so, &why);

        if (!schedule)
        {
            return fail("/" + name, why);
        }

        pp->schedules.emplace(name, *schedule);
    }

    return true;
}

bool ProductParser::pins(const base::Json& o, ProductPolicy* pp)
{
    for (const auto& [name, pv] : o.object())
    {
        const auto version = Parse::version(pv);

        if (!version)
        {
            return fail("", "invalid pin '" + name + "'");
        }

        pp->pins.emplace(name, *version);
    }

    return true;
}

bool ProductParser::overrides(const base::Json& o, ProductPolicy* pp)
{
    for (const auto& [platform, chans] : o.object())
    {
        for (const auto& [channel, cv] : chans.object())
        {
            const auto version = Parse::version(cv);

            if (!version)
            {
                return fail("", "invalid override " + platform + "/" + channel);
            }

            pp->platformOverrides[platform].emplace(channel, *version);
        }
    }

    return true;
}

} // namespace updraft
