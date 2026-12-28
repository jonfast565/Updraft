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

std::optional<Version> Policy::pinned(const ProductPolicy& policy, const ResolveContext& ctx, std::string* reason)
{
    if (const auto found = policy.pins.find("machine:" + ctx.machineId); found != policy.pins.end())
    {
        *reason = "pinned (machine)";

        return found->second;
    }

    for (const std::string& group : ctx.hostGroups)
    {
        if (const auto found = policy.pins.find("host-group:" + group); found != policy.pins.end())
        {
            *reason = "pinned (host-group " + group + ")";

            return found->second;
        }
    }

    return std::nullopt;
}

bool Policy::fromChannel(const ProductPolicy& policy, const ChannelTarget& channel, const ResolveContext& ctx,
                         std::optional<Version>* target, std::string* reason)
{
    // The rollout bucket only gates moving *up* to the channel version.
    // Recalls (channel lowered, or installed version recalled) apply to every machine.
    const int bucket = Rollout::bucket(ctx.machineId, ctx.product, channel.version.toString());

    if (ctx.installed && *ctx.installed > channel.version)
    {
        *target = channel.version;
        *reason = "channel " + ctx.channel + " lowered below installed version";

        return true;
    }

    if (bucket < channel.rolloutPct)
    {
        *target = channel.version;
        *reason = "channel " + ctx.channel;

        return true;
    }

    if (!ctx.installed)
    {
        *target = channel.previous;
        *reason = "outside staged rollout; installing previous";

        return true;
    }

    if (policy.isRecalled(*ctx.installed))
    {
        *target = channel.previous ? channel.previous : std::optional<Version>(channel.version);
        *reason = "installed version recalled; leaving it regardless of rollout";

        return true;
    }

    if (channel.previous && *ctx.installed < *channel.previous)
    {
        *target = channel.previous;
        *reason = "outside staged rollout; catching up to previous";

        return true;
    }

    *reason =
        "outside staged rollout (bucket " + std::to_string(bucket) + " >= " + std::to_string(channel.rolloutPct) + "%)";

    return false; // stay where we are
}

bool Policy::fromPlatformOrChannel(const ProductPolicy& policy, const ChannelTarget* channel, const ResolveContext& ctx,
                                   std::optional<Version>* target, std::string* reason)
{
    const auto platform = policy.platformOverrides.find(ctx.platform);
    const auto* overrides = platform == policy.platformOverrides.end() ? nullptr : &platform->second;
    if (overrides && overrides->count(ctx.channel))
    {
        *target = overrides->at(ctx.channel);
        *reason = "platform override";

        return true;
    }

    if (!channel)
    {
        *reason = "channel '" + ctx.channel + "' not defined";

        return false;
    }

    return fromChannel(policy, *channel, ctx, target, reason);
}

Resolution::Action Policy::actionFor(const Version& target, const std::optional<Version>& installed)
{
    if (!installed)
    {
        return Resolution::Action::Install;
    }

    if (target > *installed)
    {
        return Resolution::Action::Upgrade;
    }

    return target < *installed ? Resolution::Action::Downgrade : Resolution::Action::None;
}

Resolution Policy::resolve(const ResolveContext& ctx) const
{
    Resolution resolution;
    const ProductPolicy* policy = product(ctx.product);

    if (!policy)
    {
        resolution.reason = "product not in policy";
        return resolution;
    }

    const auto found = policy->channels.find(ctx.channel);
    const ChannelTarget* channel = found == policy->channels.end() ? nullptr : &found->second;

    // 1. Pins
    std::optional<Version> target = pinned(*policy, ctx, &resolution.reason);

    // 2. Platform override, 3. channel with staged rollout
    if (!target && !fromPlatformOrChannel(*policy, channel, ctx, &target, &resolution.reason))
    {
        return resolution;
    }

    // 4. Recall guard
    if (target && policy->isRecalled(*target))
    {
        const std::optional<Version> fallback = channel ? channel->previous : std::nullopt;

        if (!fallback || policy->isRecalled(*fallback))
        {
            resolution.action = Resolution::Action::Blocked;
            resolution.reason += "; target recalled and no safe previous version";
            return resolution;
        }

        target = fallback;
        resolution.reason += "; target recalled, using previous";
    }

    if (!target)
    {
        resolution.reason = "no target version";
        return resolution;
    }

    resolution.target = target;
    resolution.action = actionFor(*target, ctx.installed);
    return resolution;
}

} // namespace updraft
