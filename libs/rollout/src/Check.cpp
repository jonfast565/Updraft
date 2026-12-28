#include "Check.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Version.h"
#include "updraft/rollout/CommandChange.h"
#include "updraft/rollout/Plan.h"
#include "updraft/rollout/Ring.h"
#include "updraft/rollout/VersionChange.h"

#include <cctype>
#include <set>

namespace updraft::rollout
{

std::string Check::ringAt(const std::vector<Ring>& rings, std::size_t at)
{
    int widest = 0;
    std::set<std::string> groups;

    for (std::size_t i = 0; i < at; ++i)
    {
        (void)ring(rings[i], &widest, &groups);
    }

    const std::string why = ring(rings[at], &widest, &groups);

    return why.empty() && widest == 100 && at + 1 < rings.size() ? "everyone can only be the last ring" : why;
}

std::string Check::rings(const Plan& p)
{
    if (p.rings.empty() || p.rings.size() > std::size_t(Plan::kMaxRings))
    {
        return "a plan needs 1 to 10 rings";
    }

    for (std::size_t i = 0; i < p.rings.size(); ++i)
    {
        if (const std::string why = ringAt(p.rings, i); !why.empty())
        {
            return "ring " + std::to_string(i + 1) + ": " + why;
        }
    }

    // pins for host groups are taken out by the last ring, so it has to reach everyone
    if (p.version && p.percentThrough(int(p.rings.size()) - 1) != 100)
    {
        return "the last ring of a version rollout must be everyone (100%)";
    }

    return {};
}

std::string Check::version(const VersionChange& v)
{
    if (!name(v.product, 100))
    {
        return "the product name is missing or not a plain name";
    }

    if (!name(v.channel, 40))
    {
        return "the channel is missing or not a plain name";
    }

    const auto parsed = base::Version::parse(v.version);
    if (!parsed || parsed->toString() != v.version)
    {
        return "the version must be written like 2.1.0";
    }

    if (!base::Fs::isAbsolute(v.policyFile))
    {
        return "the policy file needs a full path";
    }

    return {};
}

std::string Check::command(const CommandChange& c)
{
    if (!CommandChange::allowed(c.command.action))
    {
        return "a staged command must be run-script or packages (stage a product version through the policy instead)";
    }

    if (c.validForMinutes < 1 || c.validForMinutes > 30 * 24 * 60)
    {
        return "a command must be valid for between a minute and 30 days";
    }

    return {};
}

std::string Check::ring(const Ring& r, int* widest, std::set<std::string>* groups)
{
    const bool byGroup = !r.target.groups.empty();

    if (byGroup == (r.target.percent != 0))
    {
        return "name a percentage or host groups, not both";
    }

    if (!byGroup && (r.target.percent < 1 || r.target.percent > 100))
    {
        return "the percentage must be 1 to 100";
    }

    if (!byGroup && r.target.percent <= *widest)
    {
        return "each percentage must be larger than the one before";
    }

    if (!byGroup)
    {
        *widest = r.target.percent;
    }

    if (r.target.groups.size() > 20)
    {
        return "at most 20 host groups";
    }

    for (const std::string& g : r.target.groups)
    {
        if (!name(g, 40))
        {
            return "'" + g + "' is not a host group name";
        }

        if (!groups->insert(g).second)
        {
            return "host group " + g + " is named twice";
        }
    }

    if (r.soakMinutes < 0 || r.soakMinutes > Plan::kMaxSoakMinutes)
    {
        return "the soak time must be at most 30 days";
    }

    if (r.guard.maxFailurePercent < 0 || r.guard.maxFailurePercent > 99)
    {
        return "the highest failure rate must be 0 to 99%";
    }

    if (r.guard.minResults < 1 || r.guard.minResults > 100000)
    {
        return "the smallest number of results must be 1 to 100000";
    }

    return {};
}

} // namespace updraft::rollout
