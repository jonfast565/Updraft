#include "updraft/model/GoingBack.h"

#include "updraft/model/StepBack.h"

#include <algorithm>

namespace updraft
{

using base::Version;

namespace
{

std::optional<bool> older(const std::string& a, const std::string& b)
{
    const auto version = Version::parse(a);
    const auto parsedVersion = Version::parse(b);

    return version && parsedVersion ? std::optional(*version < *parsedVersion) : std::nullopt;
}

}

GoingBack::GoingBack(const Trust& trust, const Policy& policy, std::string_view signer, std::string machineId,
                     base::TimePoint now)
    : m_trust(trust),
      m_policy(policy),
      m_machine(std::move(machineId)),
      m_now(now)
{
    const Account* account = trust.file() ? trust.file()->find(signer) : nullptr;

    m_byPerson = account && account->kind == Account::Kind::Person;
}

// The fleet server may put a machine into a host group: a person's pin for that group is no word about this machine.
bool GoingBack::meantForIt(const ResolveContext& ctx, const std::string& to) const
{
    if (!ctx.ownGroups || *ctx.ownGroups == ctx.hostGroups)
    {
        return true;
    }

    ResolveContext own = ctx;
    own.hostGroups = *ctx.ownGroups;
    const Resolution resolution = m_policy.resolve(own);

    return m_policy.packageTarget(own).version == to ||
           (resolution.target && resolution.action != Resolution::Action::Blocked &&
            resolution.target->toString() == to);
}

bool GoingBack::allowed(const ResolveContext& ctx, const std::string& had, const std::string& to,
                        const Older& older) const
{
    if (m_byPerson && meantForIt(ctx, to))
    {
        return true;
    }

    const auto matches = [&](const CarriedStepBack& c)
    {
        const auto back = StepBack::parse(c.document, nullptr);

        if (!back || back->product != ctx.product || back->to != to || m_now >= back->until)
        {
            return false;
        }

        if (back->from != had && older(back->from, had).value_or(true))
        {
            return false; // newer than it says; not known is no
        }

        return m_trust.verify(DocumentKind::StepBack, Right::kPolicy, c.document, c.signatures, m_machine, m_now)
            .empty();
    };

    return std::any_of(m_policy.stepBacks.begin(), m_policy.stepBacks.end(), matches);
}

Resolution GoingBack::check(Resolution r, const ResolveContext& ctx, const std::optional<Version>& had) const
{
    using Action = Resolution::Action;

    if (!had || !r.target || r.action == Action::None || r.action == Action::Blocked || !(*r.target < *had))
    {
        return r;
    }

    if (allowed(ctx, had->toString(), r.target->toString(), older))
    {
        return r;
    }

    r.action = Action::Blocked;
    r.needsPerson = true;
    r.reason = reason(had->toString(), r.target->toString());
    return r;
}

std::string GoingBack::reason(const std::string& had, const std::string& to)
{
    return "going back from " + had + " to " + to + " needs a person's approval";
}

} // namespace updraft
