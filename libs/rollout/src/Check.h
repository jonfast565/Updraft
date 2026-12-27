// +--------------------------------------------------------------------------------------------------+
// | File:        Check.h                                                                             |
// | Description: The plan's own rules, one small check each; "" when it holds.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rollout/CommandChange.h"
#include "updraft/rollout/Plan.h"
#include "updraft/rollout/Ring.h"
#include "updraft/rollout/VersionChange.h"

#include <algorithm>
#include <cctype>
#include <set>

namespace updraft::rollout
{

// The plan's own rules, one small check each; "" when it holds.
class Check
{
public:
    static bool name(std::string_view s, std::size_t max)
    {
        const auto ok = [](char c)
        {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-' || c == '+';
        };

        return !s.empty() && s.size() <= max && std::ranges::all_of(s, ok);
    }

    static std::string change(const Plan& p)
    {
        if (p.version.has_value() == p.command.has_value())
        {
            return "a plan changes one thing: a version or a command";
        }

        return p.version ? version(*p.version) : command(*p.command);
    }

    // One ring among the others: what the earlier ones already took is what it is measured against.
    static std::string ringAt(const std::vector<Ring>& rings, std::size_t at);

    static std::string rings(const Plan& p);

private:
    static std::string version(const VersionChange& v);

    static std::string command(const CommandChange& c);

    static std::string ring(const Ring& r, int* widest, std::set<std::string>* groups);
};

} // namespace updraft::rollout
