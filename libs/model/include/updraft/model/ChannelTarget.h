// +--------------------------------------------------------------------------------------------------+
// | File:        ChannelTarget.h                                                                     |
// | Description: What a channel should be on: the version, how far it is rolled out, and when it is  |
// |              forced, installed or fetched.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/model/Export.h"

#include <optional>

namespace updraft
{

struct UPDRAFT_MODEL_EXPORT ChannelTarget
{
    base::Version version;
    int rolloutPct = 100;                  // 0..100
    std::optional<base::Version> previous; // where machines outside the rollout / recalled go
    // Machines that ask before installing (agent install_mode "ask" / "download-only") install this version anyway once
    // it has waited this long for approval (a security fix). -1 = never forced.
    int forceAfterHours = -1;
    // Scheduled install: machines download this version at once but do not install it before this moment (a date and
    // time; without a UTC offset it is each machine's local time). The publisher's floor: nothing overrides it.
    std::optional<base::TimePoint> installAt;
    // Machines outside the staged rollout download the target anyway and hold it, so widening the rollout installs at
    // once.
    bool predownload = false;
    // A version to download and hold without making it the target yet (announce now, release later).
    std::optional<base::Version> next;
};

} // namespace updraft
