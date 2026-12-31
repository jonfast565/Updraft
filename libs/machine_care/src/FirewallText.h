// +--------------------------------------------------------------------------------------------------+
// | File:        FirewallText.h                                                                      |
// | Description: Finds the first listening port in use that a firewall would have no rule to let in. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/Listener.h"

#include <algorithm>

namespace updraft::agent
{

class FirewallText
{
public:
    // The first of them that `lets` says nothing for.
    template <class Lets>
    static std::string firstShutOut(const std::vector<Listener>& all, const std::vector<std::string>& ours,
                                    const Lets& lets)
    {
        const auto matches = [&](const Listener& l)
        {
            return l.needed(ours) && !lets(l);
        };

        const auto it = std::ranges::find_if(all, matches);

        return it == all.end() ? "" : "no-rule: " + it->words();
    }
};

} // namespace updraft::agent
