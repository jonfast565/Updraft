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
    for (const auto& [name, channel] : o.object())
    {
        const std::string at = "/" + name;
        ChannelTarget target;
        const auto version = Parse::version(channel["version"]);

        if (!version)
        {
            return fail(at, "invalid version");
        }

        target.version = *version;
        target.rolloutPct = Parse::intOr(channel["rollout_pct"], 100);

        if (target.rolloutPct < 0 || target.rolloutPct > 100)
        {
            return fail(at, "rollout_pct out of range");
        }

        target.forceAfterHours = Parse::intOr(channel["force_after_hours"], -1);

        if (target.forceAfterHours < -1 || target.forceAfterHours > 24 * 365)
        {
            return fail(at, "force_after_hours out of range");
        }

        if (channel.contains("install_at") &&
            !(target.installAt = InstallSchedule::parseTime(channel["install_at"].asString())))
        {
            return fail(at, "install_at must be a date and time like 2026-12-20T02:00 or 2026-12-20T02:00:00Z");
        }

        target.predownload = channel["predownload"].asBool(false);

        if (channel.contains("next") && !(target.next = Parse::version(channel["next"])))
        {
            return fail(at, "invalid next");
        }

        if (channel.contains("previous") && !(target.previous = Parse::version(channel["previous"])))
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

bool ProductParser::overridesOf(const std::string& platform, const base::Json& channels, ProductPolicy* pp)
{
    for (const auto& [channel, text] : channels.object())
    {
        const auto version = Parse::version(text);

        if (!version)
        {
            return fail("", "invalid override " + platform + "/" + channel);
        }

        pp->platformOverrides[platform].emplace(channel, *version);
    }

    return true;
}

bool ProductParser::overrides(const base::Json& o, ProductPolicy* pp)
{
    for (const auto& [platform, channels] : o.object())
    {
        if (!overridesOf(platform, channels, pp))
        {
            return false;
        }
    }

    return true;
}

} // namespace updraft
