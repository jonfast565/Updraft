#include "updraft/model/PolicyTarget.h"

namespace updraft
{

bool PolicyTarget::moveOn(base::TimePoint* time) const
{
    bool hasMoved = false;

    for (const InstallSchedule& schedule : publisher)
    {
        if (!schedule.allows(*time))
        {
            *time = schedule.nextAllowed(*time);

            hasMoved = true;
        }
    }

    return hasMoved;
}

base::TimePoint PolicyTarget::nextAllowed(base::TimePoint now) const
{
    base::TimePoint time = now;

    for (int round = 0; round < 4; ++round)
    {
        // one schedule's next slot can fall outside another's: a few rounds settle it
        if (!moveOn(&time))
        {
            break;
        }
    }

    return time;
}

std::optional<base::TimePoint> PolicyTarget::waitsUntil(base::TimePoint now) const
{
    const base::TimePoint time = nextAllowed(now);

    return time > now ? std::optional<base::TimePoint>(time) : std::nullopt;
}

const ChannelTarget* PolicyTarget::channel(const Policy& policy, const ResolveContext& ctx)
{
    const ProductPolicy* pp = policy.product(ctx.product);

    if (!pp)
    {
        return nullptr;
    }

    const auto it = pp->channels.find(ctx.channel);

    return it == pp->channels.end() ? nullptr : &it->second;
}

std::vector<InstallSchedule> PolicyTarget::schedulesFor(const Policy& policy, const ResolveContext& ctx)
{
    std::vector<InstallSchedule> out;
    const ProductPolicy* product = policy.product(ctx.product);

    if (!product)
    {
        return out;
    }

    for (const std::string& group : ctx.hostGroups)
    {
        if (const auto it = product->schedules.find("host-group:" + group); it != product->schedules.end())
        {
            out.push_back(it->second);
        }
    }

    return out;
}

PolicyTarget PolicyTarget::of(const Policy& policy, const ResolveContext& ctx, const Resolution& res)
{
    PolicyTarget target;
    target.publisher = schedulesFor(policy, ctx);
    const ChannelTarget* onChannel = channel(policy, ctx);

    if (!onChannel || !res.target || onChannel->version != *res.target)
    {
        return target;
    }

    target.forceAfterHours = onChannel->forceAfterHours;

    if (onChannel->installAt)
    {
        target.floor = onChannel->installAt;

        InstallSchedule schedule;
        schedule.notBefore = *onChannel->installAt;

        target.publisher.push_back(schedule);
    }

    return target;
}

std::optional<PolicyTarget::Ahead> PolicyTarget::fetchAhead(const Policy& policy, const ResolveContext& ctx,
                                                            const Resolution& res, std::string_view failedVersion)
{
    const ProductPolicy* pp = policy.product(ctx.product);
    const ChannelTarget* ct = channel(policy, ctx);

    if (!pp || !ct)
    {
        return std::nullopt;
    }

    const auto fits = [&](const base::Version& v)
    {
        return !pp->isRecalled(v) && (!ctx.installed || *ctx.installed < v) && (!res.target || *res.target != v) &&
               failedVersion != v.toString();
    };

    if (ct->next && fits(*ct->next))
    {
        return Ahead
        {
            *ct->next,
            "next"
        };
    }

    const bool outsideRollout = !res.target || res.reason.rfind("outside staged rollout", 0) == 0;
    if (ct->predownload && fits(ct->version) && outsideRollout)
    {
        return Ahead
        {
            ct->version,
            "rollout"
        };
    }

    return std::nullopt;
}

} // namespace updraft
