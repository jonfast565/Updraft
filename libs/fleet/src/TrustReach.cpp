#include "updraft/fleet/TrustReach.h"

#include <algorithm>
#include <tuple>

namespace updraft::fleet
{

using base::Json;

std::string TrustReach::count(std::size_t n)
{
    return std::to_string(n) + (n == 1 ? " machine" : " machines");
}

std::string TrustReach::nameOf(const Json& m)
{
    for (const char* key : { "label", "hostname" })
    {
        if (const std::string& one = m[key].asString(); !one.empty())
        {
            return one;
        }
    }

    return m["id"].asString().substr(0, 12);
}

TrustReach TrustReach::of(const Json& machines, std::int64_t serial)
{
    TrustReach reach;

    for (const Json& m : machines.array())
    {
        ++reach.all;

        const Json& trust = m["trust"];
        const auto has = trust["serial"].integer();
        const std::string& problem = trust["problem"].asString();
        if (!has)
        {
            ++reach.silent;
        }
        else if (*has >= serial && problem.empty())
        {
            ++reach.have;
        }
        else
        {
            reach.late.push_back({ m["id"].asString(), nameOf(m), m["last_seen"].asString(), *has, problem });
        }
    }

    const auto isBefore = [](const Late& a, const Late& b)
    {
        return std::tuple(a.problem.empty(), a.has, a.name) < std::tuple(b.problem.empty(), b.has, b.name);
    };

    std::stable_sort(reach.late.begin(), reach.late.end(), isBefore);
    return reach;
}

std::string TrustReach::Late::text() const
{
    if (problem == "damaged")
    {
        return "its trust file is damaged: set it up again";
    }

    return problem.empty() ? "has " + std::to_string(has) : "refuses a newer one than " + std::to_string(has);
}

std::string TrustReach::text() const
{
    if (all == 0)
    {
        return "No machines yet";
    }

    if (!late.empty())
    {
        return std::to_string(late.size()) + " of " + count(all) + (late.size() == 1 ? " is behind" : " are behind");
    }

    if (silent == all)
    {
        return "No machine says which it has";
    }

    return silent == 0 ? (all == 1 ? "The one machine has it" : "All " + count(all) + " have it")
                       : count(have) + " of " + std::to_string(all) + (have == 1 ? " has it" : " have it") +
                             ", the others don't say";
}

} // namespace updraft::fleet
