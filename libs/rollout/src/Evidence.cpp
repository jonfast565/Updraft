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
    const auto one = [](const std::string& s)
    {
        return base::Url::percentEncode(s);
    };

    if (!p.version)
    {
        return "/admin/rollout?commands=" + one(base::Text::join(p.commandIds(), ","));
    }

    return "/admin/rollout?product=" + one(p.version->product) + "&version=" + one(p.version->version) +
           "&after=" + std::to_string(p.started() ? p.approvedRings.front().mark : 0);
}

// An install that ended. The ring is the one that was open when the machine first tried, and never changes.
Answer Evidence::versionAnswer(const Plan& p, const Json& r, const Inventory& inv)
{
    Answer answer;
    answer.machine = r["machine"].asString();

    const std::int64_t first = r["first"].asInt();
    for (std::size_t i = 0; i < p.approvedRings.size(); ++i)
    {
        if (first > p.approvedRings[i].mark)
        {
            answer.ring = int(i);
        }
    }

    const std::string& outcome = r["outcome"].asString();
    const std::string& code = r["code"].asString();

    if (code == "cancelled")
    {
        answer.detail = "cancelled";
        return answer;
    }

    if (outcome == "failed" || outcome == "rolledback")
    {
        answer.outcome = Outcome::Failed;
        answer.detail = outcome == "rolledback" ? "rolled back" : code;
        return answer;
    }

    if (outcome != "succeeded")
    {
        answer.detail = outcome;
        return answer;
    }

    const Inventory::Machine* machine = inv.find(answer.machine);

    if (!machine || machine->offline)
    {
        answer.detail = "offline";
        return answer;
    }

    const auto have = machine->products.find(p.version->product);
    if (have != machine->products.end())
    {
        const auto installed = base::Version::parse(have->second.installed);
        const auto want = base::Version::parse(p.version->version);
        if (!installed || !want || *installed != *want)
        {
            answer.detail = "no longer on this version";
            return answer;
        }
    }

    answer.outcome = Outcome::Healthy;
    return answer;
}

// A command's result. "applied" alone only says the agent took it; a job is healthy when its final result is.
Answer Evidence::commandAnswer(const Plan& p, const Json& r, const Inventory& inv)
{
    Answer answer;
    answer.machine = r["machine"].asString();
    answer.ring = p.ringOf(r["command"].asString(), answer.machine);
    const std::string& outcome = r["outcome"].asString();
    const std::string& code = r["code"].asString();

    if (outcome == "refused")
    {
        answer.outcome = Outcome::Refused;
        answer.detail = code;
        return answer;
    }

    if (code == "cancelled")
    {
        answer.detail = code;
        return answer;
    }

    if (outcome == "failed")
    {
        answer.outcome = Outcome::Failed;
        answer.detail = code;
        return answer;
    }

    if (outcome != "applied" || !r["final"].asBool(false))
    {
        answer.detail = code.empty() ? "running" : code;
        return answer;
    }

    const Inventory::Machine* machine = inv.find(answer.machine);
    if (!machine || machine->offline)
    {
        answer.detail = "offline";
        return answer;
    }

    answer.outcome = Outcome::Healthy;
    return answer;
}

void Evidence::countByGroups(const Plan& plan, const Inventory::Machine& machine, int rings, std::vector<int>* reach)
{
    for (int i = 0; i < rings; ++i)
    {
        if (machine.in(plan.rings[std::size_t(i)].target.groups))
        {
            ++(*reach)[std::size_t(i)];
        }
    }
}

// How many machines each signed ring was for. A host group's are known by name; a percentage's only the agents know, so
// it can be sized for the newest ring alone: all rings together, less what belongs to the earlier ones.
void Evidence::versionReach(const Plan& plan, const Inventory& inventory, Observation* observation)
{
    const int last = int(plan.approvedRings.size()) - 1;
    std::set<std::string> answered;
    std::vector<int> reach(plan.approvedRings.size(), 0);

    for (const Answer& answer : observation->answers)
    {
        answered.insert(answer.machine);
        ++reach[std::size_t(answer.ring)];
    }

    const auto want = base::Version::parse(plan.version->version);
    for (const Inventory::Machine& machine : inventory.machines)
    {
        const auto it = machine.products.find(plan.version->product);

        if (it == machine.products.end() || answered.count(machine.id))
        {
            continue;
        }

        const auto have = base::Version::parse(it->second.installed);
        if (have && want && *have == *want)
        {
            ++observation->already;
            continue;
        }

        countByGroups(plan, machine, last, &reach);
    }

    const Members::Reach all = Members::reachThrough(plan, last, inventory);
    int earlier = 0;

    for (int i = 0; i < last; ++i)
    {
        const std::size_t ring = std::size_t(i);

        earlier += reach[ring];
        observation->reach[ring] = plan.rings[ring].target.groups.empty() ? -1 : reach[ring];
    }

    observation->reach.back() = std::max(0, all.machines - earlier - observation->already);
    observation->reachEstimate = all.estimate;
}

std::optional<Observation> Evidence::read(const Plan& p, const Json& reply, const Inventory& inv, std::string* why)
{
    Observation observation;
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

    observation.now = *now;
    observation.mark = *mark;

    for (const Json& c : reply["commands"].array())
    {
        observation.known.push_back(c.asString());
    }

    if (!p.started())
    {
        return observation;
    }

    std::set<std::string> seen;
    for (const Json& r : reply["results"].array())
    {
        Answer answer = p.version ? versionAnswer(p, r, inv) : commandAnswer(p, r, inv);
        const auto at = base::Time::parseIso(r["at"].asString());

        if (!at || answer.ring < 0 || answer.machine.empty() || !seen.insert(answer.machine).second)
        {
            continue;
        }

        answer.at = *at;
        observation.answers.push_back(std::move(answer));
    }

    observation.reach.assign(p.approvedRings.size(), -1);

    if (p.version)
    {
        versionReach(p, inv, &observation);
        return observation;
    }

    for (std::size_t i = 0; i < p.approvedRings.size(); ++i)
    {
        observation.reach[i] = 0;

        for (const Send& s : p.approvedRings[i].sends)
        {
            observation.reach[i] += int(s.machines.size());
        }
    }

    return observation;
}

} // namespace updraft::rollout
