// +--------------------------------------------------------------------------------------------------+
// | File:        HeldRelease.h                                                                       |
// | Description: What is written down, and said, of a release that is downloaded and verified and    |
// |              must not be installed yet. reason: approval | attended | window | scheduled |       |
// |              in-use | rollout | next.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/Export.h"
#include "updraft/agent_install/HoldRule.h"
#include "updraft/agent_install/InstallJob.h"
#include "updraft/agent_install/PendingRelease.h"
#include "updraft/base/Time.h"

#include <optional>
#include <string>

namespace updraft::agent
{

// What is written down, and said, of a release that is downloaded and verified and must not be installed yet.
// reason: approval | attended | window | scheduled | in-use | rollout | next.
struct UPDRAFT_AGENT_INSTALL_EXPORT HeldRelease
{
    std::string reason;
    std::optional<base::TimePoint> until;
    base::TimePoint now;
    std::string mode;                     // the product's install mode
    std::optional<base::TimePoint> floor; // the publisher's: it is not forced before that

    PendingRelease record(const InstallJob& job, const PendingRelease& old, const HoldRule::Merge& merge) const;
    std::string message(const std::string& version) const;
};

} // namespace updraft::agent
