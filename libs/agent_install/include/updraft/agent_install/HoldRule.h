// +--------------------------------------------------------------------------------------------------+
// | File:        HoldRule.h                                                                          |
// | Description: A downloaded, verified release waits ("is held") for a reason: approval, a window,  |
// |              a scheduled time, an attended installer, or, fetched ahead of time, a rollout that  |
// |              has not reached this machine yet ("rollout") or an announced next release ("next"). |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/Export.h"

#include <string_view>

namespace updraft::agent
{

// A downloaded, verified release waits ("is held") for a reason: approval, a window, a scheduled time, an attended
// installer, or, fetched ahead of time, a rollout that has not reached this machine yet ("rollout") or an announced
// next release ("next"). This decides how a new hold relates to the one already waiting for the same product.
class UPDRAFT_AGENT_INSTALL_EXPORT HoldRule
{
public:
    struct Merge
    {
        bool keepOld = false;      // the new hold is dropped: the waiting release stays
        bool keepSince = false;    // the waiting time keeps counting from the old hold
        bool keepApproval = false; // the user's approval and chosen time carry over
    };

    static bool fetchedAhead(std::string_view reason) { return reason == "rollout" || reason == "next"; }

    // `oldVersion` is empty when nothing is waiting.
    static Merge merge(std::string_view oldVersion, std::string_view oldReason, std::string_view newVersion,
                       std::string_view newReason)
    {
        const bool same = !oldVersion.empty() && oldVersion == newVersion;
        const bool ahead = fetchedAhead(newReason);
        const bool oldAhead = fetchedAhead(oldReason);
        Merge currentMerge;

        // a package fetched ahead of time never replaces the release that is waiting for this machine's own target
        currentMerge.keepOld = ahead && !oldVersion.empty() && !same && !oldAhead;

        // once a package fetched ahead becomes this machine's update, its waiting time starts then
        currentMerge.keepSince = same && !(oldAhead && !ahead);
        currentMerge.keepApproval = same;

        return currentMerge;
    }
};

} // namespace updraft::agent
