#include "updraft/model/PolicyTarget.h"

namespace updraft
{

base::TimePoint PolicyTarget::nextAllowed(base::TimePoint now) const
{
    base::TimePoint t = now;

    for (int round = 0; round < 4; ++round)
    {
        // one schedule's next slot can fall outside another's: a few rounds settle it
        bool all = true;

        for (const InstallSchedule& s : publisher)
        {
            if (!s.allows(t))
            {
                t = s.nextAllowed(t);
                all = false;
            }
        }

        if (all)
        {
            break;
        }
    }

    return t;
}

std::optional<base::TimePoint> PolicyTarget::waitsUntil(base::TimePoint now) const
{
    const base::TimePoint t = nextAllowed(now);
    return t > now ? std::optional<base::TimePoint>(t) : std::nullopt;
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

PolicyTarget PolicyTarget::of(const Policy& policy, const ResolveContext& ctx, const Resolution& res)
{
    PolicyTarget t;

    if (const ProductPolicy* pp = policy.product(ctx.product))
    {
        for (const std::string& g : ctx.hostGroups)
        {
            if (const auto it = pp->schedules.find("host-group:" + g); it != pp->schedules.end())
            {
                t.publisher.push_back(it->second);
            }
        }
    }

    const ChannelTarget* ct = channel(policy, ctx);

    if (!ct || !res.target || ct->version != *res.target)
    {
        return t;
    }

    t.forceAfterHours = ct->forceAfterHours;

    if (ct->installAt)
    {
        t.floor = ct->installAt;
        InstallSchedule s;
        s.notBefore = *ct->installAt;
        t.publisher.push_back(s);
    }

    return t;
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
