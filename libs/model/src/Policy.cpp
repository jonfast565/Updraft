#include "updraft/model/Policy.h"

#include "updraft/base/Json.h"
#include "updraft/base/LocalTime.h"
#include "updraft/model/Rollout.h"
#include "updraft/model/StepBack.h"

namespace updraft
{

using base::Json;
using base::Version;

namespace
{

class Parse
{
public:
    static std::optional<Version> version(const Json& v) { return Version::parse(v.asString()); }

    // A whole number that fits an int, else `def` (absent, not a number, fractional or out of range).
    static int intOr(const Json& v, int def)
    {
        const auto n = v.integer();
        return n && *n >= INT32_MIN && *n <= INT32_MAX ? int(*n) : def;
    }

    static bool startsWith(std::string_view s, std::string_view prefix) { return s.substr(0, prefix.size()) == prefix; }
};

// The parse of one product; any problem names its place and rejects the whole policy.
class ProductParser
{
public:
    explicit ProductParser(std::string name)
        : m_name(std::move(name))
    {}

    const std::string& error() const { return m_error; }

    std::optional<ProductPolicy> parse(const Json& po)
    {
        ProductPolicy pp;

        if (!channels(po["channels"], &pp) || !recalled(po["recalled"], &pp) || !schedules(po["schedules"], &pp) ||
            !pins(po["pins"], &pp) || !overrides(po["platform_overrides"], &pp))
        {
            return std::nullopt;
        }

        return pp;
    }

private:
    bool fail(const std::string& where, const std::string& why)
    {
        m_error = m_name + where + ": " + why;
        return false;
    }

    bool channels(const Json& o, ProductPolicy* pp)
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

    bool recalled(const Json& a, ProductPolicy* pp)
    {
        for (const Json& r : a.array())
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

    bool schedules(const Json& o, ProductPolicy* pp)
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

    bool pins(const Json& o, ProductPolicy* pp)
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

    bool overrides(const Json& o, ProductPolicy* pp)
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

    std::string m_name, m_error;
};

// The "packages" entry of one package product: plain version strings only, every unknown key refused.
class PackageParser
{
public:
    explicit PackageParser(std::string name)
        : m_name("packages/" + std::move(name))
    {}

    const std::string& error() const { return m_error; }

    std::optional<PackagePolicy> parse(const Json& po)
    {
        if (!keys(po))
        {
            return std::nullopt;
        }

        PackagePolicy pp;

        if (!versions(po["channels"], "", &pp.channels) || !pins(po["pins"], &pp))
        {
            return std::nullopt;
        }

        for (const auto& [platform, chans] : po["platform_overrides"].object())
        {
            if (!versions(chans, "/" + platform, &pp.platformOverrides[platform]))
            {
                return std::nullopt;
            }
        }

        return pp;
    }

private:
    bool refuse(const std::string& where, const std::string& why)
    {
        m_error = m_name + where + ": " + why;
        return false;
    }

    bool keys(const Json& po)
    {
        if (!po.isObject())
        {
            return refuse("", "must be an object");
        }

        for (const auto& [key, v] : po.object())
        {
            if (key != "channels" && key != "pins" && key != "platform_overrides")
            {
                return refuse(
                    "",
                    "'" + key +
                        "' is not read for a package product (only channels, pins and platform_overrides: no rollout, recall or schedule)");
            }
        }

        return true;
    }

    bool versions(const Json& o, const std::string& where, std::map<std::string, std::string>* out)
    {
        if (!o.isNull() && !o.isObject())
        {
            return refuse(where, "must be an object");
        }

        for (const auto& [channel, v] : o.object())
        {
            if (!v.isString() || !PackagePolicy::validVersion(v.asString()))
            {
                return refuse(where + "/" + channel, "a package channel names one version string or \"latest\"");
            }

            out->emplace(channel, v.asString());
        }

        return true;
    }

    bool pins(const Json& o, PackagePolicy* pp)
    {
        for (const auto& [name, v] : o.object())
        {
            if (!Parse::startsWith(name, "machine:") && !Parse::startsWith(name, "host-group:"))
            {
                return refuse("", "pin '" + name + "' must be machine:<id> or host-group:<name>");
            }

            if (!v.isString() || !PackagePolicy::validVersion(v.asString()) || v.asString() == "latest")
            {
                return refuse("", "invalid pin '" + name + "'");
            }

            pp->pins.emplace(name, v.asString());
        }

        return true;
    }

    std::string m_name, m_error;
};

// "" or what is wrong with it.
std::string readStepBacks(const Json& list, std::vector<CarriedStepBack>* out)
{
    if (list.isNull())
    {
        return {};
    }

    if (!list.isArray() || list.size() > Policy::kMaxStepBacks)
    {
        return "step_backs is not valid";
    }

    for (const Json& o : list.array())
    {
        std::string why;
        CarriedStepBack c{ o["document"].asString(), o["signatures"].asString() };

        if (!StepBack::parse(c.document, &why) || !Signatures::parse(c.signatures, &why))
        {
            return why;
        }

        out->push_back(std::move(c));
    }

    return {};
}

std::optional<Policy> failed(std::string* error, const std::string& msg)
{
    if (error)
    {
        *error = "policy: " + msg;
    }

    return std::nullopt;
}

} // namespace

const ProductPolicy* Policy::product(std::string_view name) const
{
    const auto it = products.find(std::string(name));
    return it == products.end() ? nullptr : &it->second;
}

std::optional<Policy> Policy::fromJson(std::string_view json, std::string* error)
{
    std::string perr;
    const auto doc = Json::parse(json, &perr);

    if (!doc || !doc->isObject())
    {
        return failed(error, "invalid JSON: " + (doc ? std::string("not an object") : perr));
    }

    const Json& root = *doc;
    Policy p;
    p.serial = root["serial"].integer().value_or(-1);

    if (p.serial < 0)
    {
        return failed(error, "missing or invalid serial");
    }

    p.format = Parse::intOr(root["format"], 1);

    if (p.format < 1 || p.format > kSupportedFormat)
    {
        return failed(error, "format " + std::to_string(p.format) +
                                 " needs a newer version of Updraft (this one reads up to " +
                                 std::to_string(kSupportedFormat) + ")");
    }

    if (root.contains("expires"))
    {
        p.expires = base::Time::parseIso(root["expires"].asString());

        if (!p.expires)
        {
            return failed(error, "expires must be a date and time with its UTC offset");
        }
    }

    for (const auto& [name, po] : root["products"].object())
    {
        ProductParser parser(name);
        auto pp = parser.parse(po);

        if (!pp)
        {
            return failed(error, parser.error());
        }

        p.products.emplace(name, std::move(*pp));
    }

    if (root.contains("packages") && !root["packages"].isObject())
    {
        return failed(error, "packages must be an object");
    }

    for (const auto& [name, po] : root["packages"].object())
    {
        if (p.products.contains(name))
        {
            return failed(error, name + " is both a product and a package product");
        }

        PackageParser parser(name);
        auto pp = parser.parse(po);

        if (!pp)
        {
            return failed(error, parser.error());
        }

        p.packages.emplace(name, std::move(*pp));
    }

    if (const std::string why = readStepBacks(root["step_backs"], &p.stepBacks); !why.empty())
    {
        return failed(error, why);
    }

    return p;
}

std::string Policy::refusal(std::int64_t least, base::TimePoint now) const
{
    const std::string name = "Policy " + std::to_string(serial);

    if (serial < least)
    {
        return name + " is older than the " + std::to_string(least) + " this computer's settings ask for";
    }

    if (expired(now))
    {
        return name + " expired " + base::LocalTime::text(*expires) +
               ", so nothing new is installed until there is a newer one. Is this computer's clock right?";
    }

    return {};
}

bool PackagePolicy::validVersion(std::string_view v)
{
    if (v.empty() || v.size() > 128)
    {
        return false;
    }

    const auto alnum = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    };

    if (!alnum(v.front()))
    {
        return false;
    }

    for (char c : v)
    {
        if (!alnum(c) && std::string_view("+._-:~").find(c) == std::string_view::npos)
        {
            return false;
        }
    }

    return true;
}

std::vector<std::string> ResolveContext::groupsIn(std::string_view ownFile)
{
    std::vector<std::string> out;

    const auto own = base::Json::parse(ownFile);
    if (own)
    {
        for (const base::Json& g : (*own)["host_groups"].array())
        {
            out.push_back(g.asString());
        }
    }

    return out;
}

PackageTarget Policy::packageTarget(const ResolveContext& ctx) const
{
    const auto it = packages.find(ctx.product);

    if (it == packages.end())
    {
        return { {}, "product not in policy" };
    }

    const PackagePolicy& pp = it->second;

    if (auto m = pp.pins.find("machine:" + ctx.machineId); m != pp.pins.end())
    {
        return { m->second, "pinned (machine)" };
    }

    for (const std::string& g : ctx.hostGroups)
    {
        if (auto h = pp.pins.find("host-group:" + g); h != pp.pins.end())
        {
            return { h->second, "pinned (host-group " + g + ")" };
        }
    }

    if (const auto pov = pp.platformOverrides.find(ctx.platform); pov != pp.platformOverrides.end())
    {
        if (const auto c = pov->second.find(ctx.channel); c != pov->second.end())
        {
            return { c->second, "platform override" };
        }
    }

    if (const auto c = pp.channels.find(ctx.channel); c != pp.channels.end())
    {
        return { c->second, "channel " + ctx.channel };
    }

    return { {}, "no target for channel " + ctx.channel };
}

Resolution Policy::resolve(const ResolveContext& ctx) const
{
    Resolution r;
    const ProductPolicy* pp = product(ctx.product);

    if (!pp)
    {
        r.reason = "product not in policy";
        return r;
    }

    std::optional<Version> target;
    std::optional<Version> fallback;

    // 1. Pins
    if (auto m = pp->pins.find("machine:" + ctx.machineId); m != pp->pins.end())
    {
        target = m->second;
        r.reason = "pinned (machine)";
    }
    else
    {
        for (const std::string& g : ctx.hostGroups)
        {
            if (auto h = pp->pins.find("host-group:" + g); h != pp->pins.end())
            {
                target = h->second;
                r.reason = "pinned (host-group " + g + ")";
                break;
            }
        }
    }

    const auto cit = pp->channels.find(ctx.channel);
    const ChannelTarget* ch = cit == pp->channels.end() ? nullptr : &cit->second;

    if (ch)
    {
        fallback = ch->previous;
    }

    // 2. Platform override, 3. channel with staged rollout
    if (!target)
    {
        const auto pov = pp->platformOverrides.find(ctx.platform);
        const auto povc = pov == pp->platformOverrides.end() ? nullptr : &pov->second;
        if (povc && povc->count(ctx.channel))
        {
            target = povc->at(ctx.channel);
            r.reason = "platform override";
        }
        else if (ch)
        {
            // The rollout bucket only gates moving *up* to the channel version.
            // Recalls (channel lowered, or installed version recalled) apply to every machine.
            const Version& cv = ch->version;
            const int bucket = Rollout::bucket(ctx.machineId, ctx.product, cv.toString());
            if (ctx.installed && *ctx.installed > cv)
            {
                target = cv;
                r.reason = "channel " + ctx.channel + " lowered below installed version";
            }
            else if (bucket < ch->rolloutPct)
            {
                target = cv;
                r.reason = "channel " + ctx.channel;
            }
            else if (!ctx.installed)
            {
                target = ch->previous;
                r.reason = "outside staged rollout; installing previous";
            }
            else if (pp->isRecalled(*ctx.installed))
            {
                target = ch->previous ? ch->previous : std::optional<Version>(cv);
                r.reason = "installed version recalled; leaving it regardless of rollout";
            }
            else if (ch->previous && *ctx.installed < *ch->previous)
            {
                target = ch->previous;
                r.reason = "outside staged rollout; catching up to previous";
            }
            else
            {
                r.reason = "outside staged rollout (bucket " + std::to_string(bucket) +
                           " >= " + std::to_string(ch->rolloutPct) + "%)";
                return r; // stay where we are
            }
        }
        else
        {
            r.reason = "channel '" + ctx.channel + "' not defined";
            return r;
        }
    }

    // 4. Recall guard
    if (target && pp->isRecalled(*target))
    {
        if (fallback && !pp->isRecalled(*fallback))
        {
            target = fallback;
            r.reason += "; target recalled, using previous";
        }
        else
        {
            r.action = Resolution::Action::Blocked;
            r.reason += "; target recalled and no safe previous version";
            return r;
        }
    }

    if (!target)
    {
        r.reason = "no target version";
        return r;
    }

    r.target = target;

    if (!ctx.installed)
    {
        r.action = Resolution::Action::Install;
    }
    else if (*target > *ctx.installed)
    {
        r.action = Resolution::Action::Upgrade;
    }
    else if (*target < *ctx.installed)
    {
        r.action = Resolution::Action::Downgrade;
    }
    else
    {
        r.action = Resolution::Action::None;
    }

    return r;
}

} // namespace updraft
