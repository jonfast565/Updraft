#include "updraft/model/StepBack.h"

#include "updraft/base/Json.h"

#include <algorithm>
#include <utility>

namespace updraft
{

using base::Json;
using base::Time;
using base::Version;

namespace
{

bool validVersion(const Json& v)
{
    return v.isString() && PackagePolicy::validVersion(v.asString()) && v.asString() != "latest";
}

std::optional<base::TimePoint> time(const Json& v)
{
    const auto t = v.isString() ? Time::parseIso(v.asString()) : std::nullopt;
    return t && Time::toIso(*t) == v.asString() ? t : std::nullopt;
}

std::optional<bool> older(const std::string& a, const std::string& b)
{
    const auto x = Version::parse(a), y = Version::parse(b);
    return x && y ? std::optional(*x < *y) : std::nullopt;
}

} // namespace

std::string StepBack::dump() const
{
    return Json()
        .set("format", 1)
        .set("product", product)
        .set("from", from)
        .set("to", to)
        .set("issued", Time::toIso(issued))
        .set("until", Time::toIso(until))
        .dump();
}

std::optional<StepBack> StepBack::parse(std::string_view json, std::string* why)
{
    const auto fail = [why](const char* text)
    {
        if (why)
        {
            *why = std::string("step back: ") + text;
        }

        return std::nullopt;
    };

    const auto o = json.size() > kMaxBytes ? std::nullopt : Json::parse(json);

    if (!o || !o->isObject())
    {
        return fail("it is not a small JSON object");
    }

    if ((*o)["format"].integer() != 1 || o->size() != 6)
    {
        return fail("it is of a kind this version does not know");
    }

    StepBack s;
    s.product = (*o)["product"].asString();

    if (s.product.empty() || s.product.size() > 200)
    {
        return fail("product is not valid");
    }

    if (!validVersion((*o)["from"]) || !validVersion((*o)["to"]) || (*o)["from"].asString() == (*o)["to"].asString())
    {
        return fail("from and to must be two versions");
    }

    s.from = (*o)["from"].asString();
    s.to = (*o)["to"].asString();
    const auto issued = time((*o)["issued"]), until = time((*o)["until"]);

    if (!issued || !until || *until <= *issued || *until > *issued + std::chrono::hours(24 * kMaxDays))
    {
        return fail("it must end within 90 days");
    }

    s.issued = *issued;
    s.until = *until;
    return s;
}

std::optional<CarriedStepBack> StepBack::sign(StepBack what, std::string_view secretKey, std::string* why)
{
    CarriedStepBack out
    {
        what.dump(),
        {}
    };

    if (!parse(out.document, why))
    {
        return std::nullopt;
    }

    out.signatures = Signatures::file(DocumentKind::StepBack, out.document, secretKey);

    if (!out.signatures.empty())
    {
        return out;
    }

    if (why)
    {
        *why = "that isn't an approval key";
    }

    return std::nullopt;
}

GoingBack::GoingBack(const Trust& trust, const Policy& policy, std::string_view signer, std::string machineId,
                     base::TimePoint now)
    : m_trust(trust),
      m_policy(policy),
      m_machine(std::move(machineId)),
      m_now(now)
{
    const Account* a = trust.file() ? trust.file()->find(signer) : nullptr;
    m_byPerson = a && a->kind == Account::Kind::Person;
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
    const Resolution r = m_policy.resolve(own);
    return m_policy.packageTarget(own).version == to ||
           (r.target && r.action != Resolution::Action::Blocked && r.target->toString() == to);
}

bool GoingBack::allowed(const ResolveContext& ctx, const std::string& had, const std::string& to,
                        const Older& older) const
{
    if (m_byPerson && meantForIt(ctx, to))
    {
        return true;
    }

    return std::any_of(
        m_policy.stepBacks.begin(), m_policy.stepBacks.end(),
        [&](const CarriedStepBack& c)
        {
            const auto s = StepBack::parse(c.document, nullptr);

            if (!s || s->product != ctx.product || s->to != to || m_now >= s->until)
            {
                return false;
            }

            if (s->from != had && older(s->from, had).value_or(true))
            {
                return false; // newer than it says; not known is no
            }

            return m_trust.verify(DocumentKind::StepBack, Right::kPolicy, c.document, c.signatures, m_machine, m_now)
                .empty();
        });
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
