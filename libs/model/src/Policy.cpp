#include "updraft/model/Policy.h"

#include "PackageParser.h"
#include "Parse.h"
#include "ProductParser.h"
#include "updraft/base/Json.h"
#include "updraft/base/LocalTime.h"
#include "updraft/model/CarriedStepBack.h"
#include "updraft/model/ChannelTarget.h"
#include "updraft/model/PackagePolicy.h"
#include "updraft/model/PackageTarget.h"
#include "updraft/model/ProductPolicy.h"
#include "updraft/model/Resolution.h"
#include "updraft/model/ResolveContext.h"
#include "updraft/model/Rollout.h"
#include "updraft/model/Signatures.h"
#include "updraft/model/StepBack.h"

namespace updraft
{

using base::Json;
using base::Version;

// "" or what is wrong with it.
std::string Policy::readStepBacks(const Json& list, std::vector<CarriedStepBack>* out)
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
        CarriedStepBack back{ o["document"].asString(), o["signatures"].asString() };

        if (!StepBack::parse(back.document, &why) || !Signatures::parse(back.signatures, &why))
        {
            return why;
        }

        out->push_back(std::move(back));
    }

    return {};
}

std::optional<Policy> Policy::failed(std::string* error, const std::string& msg)
{
    if (error)
    {
        *error = "policy: " + msg;
    }

    return std::nullopt;
}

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
    Policy policy;
    policy.serial = root["serial"].integer().value_or(-1);

    if (policy.serial < 0)
    {
        return failed(error, "missing or invalid serial");
    }

    policy.format = Parse::intOr(root["format"], 1);

    if (policy.format < 1 || policy.format > kSupportedFormat)
    {
        return failed(error, "format " + std::to_string(policy.format) +
                                 " needs a newer version of Updraft (this one reads up to " +
                                 std::to_string(kSupportedFormat) + ")");
    }

    if (root.contains("expires"))
    {
        policy.expires = base::Time::parseIso(root["expires"].asString());

        if (!policy.expires)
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

        policy.products.emplace(name, std::move(*pp));
    }

    if (root.contains("packages") && !root["packages"].isObject())
    {
        return failed(error, "packages must be an object");
    }

    for (const auto& [name, po] : root["packages"].object())
    {
        if (policy.products.contains(name))
        {
            return failed(error, name + " is both a product and a package product");
        }

        PackageParser parser(name);
        auto pp = parser.parse(po);

        if (!pp)
        {
            return failed(error, parser.error());
        }

        policy.packages.emplace(name, std::move(*pp));
    }

    if (const std::string why = readStepBacks(root["step_backs"], &policy.stepBacks); !why.empty())
    {
        return failed(error, why);
    }

    return policy;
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

PackageTarget Policy::packageTarget(const ResolveContext& ctx) const
{
    const auto it = packages.find(ctx.product);

    if (it == packages.end())
    {
        return { {}, "product not in policy" };
    }

    const PackagePolicy& pp = it->second;

    if (auto found = pp.pins.find("machine:" + ctx.machineId); found != pp.pins.end())
    {
        return { found->second, "pinned (machine)" };
    }

    for (const std::string& g : ctx.hostGroups)
    {
        if (auto found = pp.pins.find("host-group:" + g); found != pp.pins.end())
        {
            return { found->second, "pinned (host-group " + g + ")" };
        }
    }

    if (const auto pov = pp.platformOverrides.find(ctx.platform); pov != pp.platformOverrides.end())
    {
        if (const auto found = pov->second.find(ctx.channel); found != pov->second.end())
        {
            return { found->second, "platform override" };
        }
    }

    if (const auto found = pp.channels.find(ctx.channel); found != pp.channels.end())
    {
        return { found->second, "channel " + ctx.channel };
    }

    return { {}, "no target for channel " + ctx.channel };
}

Resolution Policy::resolve(const ResolveContext& ctx) const
{
    Resolution resolution;
    const ProductPolicy* pp = product(ctx.product);

    if (!pp)
    {
        resolution.reason = "product not in policy";
        return resolution;
    }

    std::optional<Version> target;
    std::optional<Version> fallback;

    // 1. Pins
    if (auto otherFound = pp->pins.find("machine:" + ctx.machineId); otherFound != pp->pins.end())
    {
        target = otherFound->second;
        resolution.reason = "pinned (machine)";
    }
    else
    {
        for (const std::string& g : ctx.hostGroups)
        {
            if (auto found = pp->pins.find("host-group:" + g); found != pp->pins.end())
            {
                target = found->second;
                resolution.reason = "pinned (host-group " + g + ")";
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
            resolution.reason = "platform override";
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
                resolution.reason = "channel " + ctx.channel + " lowered below installed version";
            }
            else if (bucket < ch->rolloutPct)
            {
                target = cv;
                resolution.reason = "channel " + ctx.channel;
            }
            else if (!ctx.installed)
            {
                target = ch->previous;
                resolution.reason = "outside staged rollout; installing previous";
            }
            else if (pp->isRecalled(*ctx.installed))
            {
                target = ch->previous ? ch->previous : std::optional<Version>(cv);
                resolution.reason = "installed version recalled; leaving it regardless of rollout";
            }
            else if (ch->previous && *ctx.installed < *ch->previous)
            {
                target = ch->previous;
                resolution.reason = "outside staged rollout; catching up to previous";
            }
            else
            {
                resolution.reason = "outside staged rollout (bucket " + std::to_string(bucket) +
                                    " >= " + std::to_string(ch->rolloutPct) + "%)";
                return resolution; // stay where we are
            }
        }
        else
        {
            resolution.reason = "channel '" + ctx.channel + "' not defined";
            return resolution;
        }
    }

    // 4. Recall guard
    if (target && pp->isRecalled(*target))
    {
        if (fallback && !pp->isRecalled(*fallback))
        {
            target = fallback;
            resolution.reason += "; target recalled, using previous";
        }
        else
        {
            resolution.action = Resolution::Action::Blocked;
            resolution.reason += "; target recalled and no safe previous version";
            return resolution;
        }
    }

    if (!target)
    {
        resolution.reason = "no target version";
        return resolution;
    }

    resolution.target = target;

    if (!ctx.installed)
    {
        resolution.action = Resolution::Action::Install;
    }
    else if (*target > *ctx.installed)
    {
        resolution.action = Resolution::Action::Upgrade;
    }
    else if (*target < *ctx.installed)
    {
        resolution.action = Resolution::Action::Downgrade;
    }
    else
    {
        resolution.action = Resolution::Action::None;
    }

    return resolution;
}

} // namespace updraft
