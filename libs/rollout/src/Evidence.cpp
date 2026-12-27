#include "updraft/rollout/Evidence.h"

#include "updraft/rollout/Answer.h"
#include "updraft/rollout/Observation.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/base/Version.h"
#include "updraft/rollout/Members.h"

#include <algorithm>
#include <set>

namespace updraft::rollout
{

using base::Json;
using Outcome = Answer::Outcome;

std::string Evidence::path(const Plan& p)
{
    const auto q = [](const std::string& s)
    {
        return base::Url::percentEncode(s);
    };

    if (!p.version)
    {
        return "/admin/rollout?commands=" + q(base::Text::join(p.commandIds(), ","));
    }

    return "/admin/rollout?product=" + q(p.version->product) + "&version=" + q(p.version->version) +
           "&after=" + std::to_string(p.started() ? p.approvedRings.front().mark : 0);
}

// An install that ended. The ring is the one that was open when the machine first tried, and never changes.
Answer Evidence::versionAnswer(const Plan& p, const Json& r, const Inventory& inv)
{
    Answer a;
    a.machine = r["machine"].asString();

    const std::int64_t first = r["first"].asInt();
    for (std::size_t i = 0; i < p.approvedRings.size(); ++i)
    {
        if (first > p.approvedRings[i].mark)
        {
            a.ring = int(i);
        }
    }

    const std::string& outcome = r["outcome"].asString();
    const std::string& code = r["code"].asString();

    if (code == "cancelled")
    {
        a.detail = "cancelled";
        return a;
    }

    if (outcome == "failed" || outcome == "rolledback")
    {
        a.outcome = Outcome::Failed;
        a.detail = outcome == "rolledback" ? "rolled back" : code;
        return a;
    }

    if (outcome != "succeeded")
    {
        a.detail = outcome;
        return a;
    }

    const Inventory::Machine* m = inv.find(a.machine);

    if (!m || m->offline)
    {
        a.detail = "offline";
        return a;
    }

    const auto have = m->products.find(p.version->product);
    if (have != m->products.end())
    {
        const auto installed = base::Version::parse(have->second.installed);
        const auto want = base::Version::parse(p.version->version);
        if (!installed || !want || *installed != *want)
        {
            a.detail = "no longer on this version";
            return a;
        }
    }

    a.outcome = Outcome::Healthy;
    return a;
}

// A command's result. "applied" alone only says the agent took it; a job is healthy when its final result is.
Answer Evidence::commandAnswer(const Plan& p, const Json& r, const Inventory& inv)
{
    Answer a;
    a.machine = r["machine"].asString();
    a.ring = p.ringOf(r["command"].asString(), a.machine);
    const std::string& outcome = r["outcome"].asString();
    const std::string& code = r["code"].asString();

    if (outcome == "refused")
    {
        a.outcome = Outcome::Refused;
        a.detail = code;
        return a;
    }

    if (code == "cancelled")
    {
        a.detail = code;
        return a;
    }

    if (outcome == "failed")
    {
        a.outcome = Outcome::Failed;
        a.detail = code;
        return a;
    }

    if (outcome != "applied" || !r["final"].asBool(false))
    {
        a.detail = code.empty() ? "running" : code;
        return a;
    }

    const Inventory::Machine* m = inv.find(a.machine);
    if (!m || m->offline)
    {
        a.detail = "offline";
        return a;
    }

    a.outcome = Outcome::Healthy;
    return a;
}

// How many machines each signed ring was for. A host group's are known by name; a percentage's only the agents know, so
// it can be sized for the newest ring alone: all rings together, less what belongs to the earlier ones.
void Evidence::versionReach(const Plan& p, const Inventory& inv, Observation* o)
{
    const int last = int(p.approvedRings.size()) - 1;
    std::set<std::string> answered;
    std::vector<int> reach(p.approvedRings.size(), 0);

    for (const Answer& a : o->answers)
    {
        answered.insert(a.machine);
        ++reach[std::size_t(a.ring)];
    }

    const auto want = base::Version::parse(p.version->version);
    for (const Inventory::Machine& m : inv.machines)
    {
        const auto it = m.products.find(p.version->product);

        if (it == m.products.end() || answered.count(m.id))
        {
            continue;
        }

        const auto have = base::Version::parse(it->second.installed);
        if (have && want && *have == *want)
        {
            ++o->already;
            continue;
        }

        for (int i = 0; i < last; ++i)
        {
            if (m.in(p.rings[std::size_t(i)].target.groups))
            {
                ++reach[std::size_t(i)];
            }
        }
    }

    const Members::Reach all = Members::reachThrough(p, last, inv);
    int earlier = 0;

    for (int i = 0; i < last; ++i)
    {
        earlier += reach[std::size_t(i)];
        o->reach[std::size_t(i)] = p.rings[std::size_t(i)].target.groups.empty() ? -1 : reach[std::size_t(i)];
    }

    o->reach.back() = std::max(0, all.machines - earlier - o->already);
    o->reachEstimate = all.estimate;
}

std::optional<Observation> Evidence::read(const Plan& p, const Json& reply, const Inventory& inv, std::string* why)
{
    Observation o;
    const auto now = base::Time::parseIso(reply["now"].asString());
    const auto mark = reply["mark"].integer();

    if (!now || !mark || *mark < 0 || !reply["results"].isArray())
    {
        if (why)
        {
            *why = "the fleet server's answer is not a rollout report";
        }

        return std::nullopt;
    }

    o.now = *now;
    o.mark = *mark;

    for (const Json& c : reply["commands"].array())
    {
        o.known.push_back(c.asString());
    }

    if (!p.started())
    {
        return o;
    }

    std::set<std::string> seen;
    for (const Json& r : reply["results"].array())
    {
        Answer a = p.version ? versionAnswer(p, r, inv) : commandAnswer(p, r, inv);
        const auto at = base::Time::parseIso(r["at"].asString());

        if (!at || a.ring < 0 || a.machine.empty() || !seen.insert(a.machine).second)
        {
            continue;
        }

        a.at = *at;
        o.answers.push_back(std::move(a));
    }

    o.reach.assign(p.approvedRings.size(), -1);

    if (p.version)
    {
        versionReach(p, inv, &o);
        return o;
    }

    for (std::size_t i = 0; i < p.approvedRings.size(); ++i)
    {
        o.reach[i] = 0;

        for (const Send& s : p.approvedRings[i].sends)
        {
            o.reach[i] += int(s.machines.size());
        }
    }

    return o;
}

} // namespace updraft::rollout
