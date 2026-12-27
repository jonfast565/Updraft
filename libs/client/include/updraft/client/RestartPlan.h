// +--------------------------------------------------------------------------------------------------+
// | File:        RestartPlan.h                                                                       |
// | Description: A restart the agent has planned, as it told the tray app.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/client/Export.h"

#include <optional>
#include <string>

namespace updraft::client
{

// A restart the agent has planned, as it told the tray app.
struct UPDRAFT_CLIENT_EXPORT RestartPlan
{
    enum class Phase
    {
        Planned,
        Warning,
        Restarting
    };
    std::string command;
    std::string by;
    // when it happens, and the latest it can be put off to
    base::TimePoint at;
    base::TimePoint latest;
    Phase phase = Phase::Planned;
    bool postpone = false; // it can still be put off

    static std::optional<RestartPlan>
    read(const base::Json& o); // null for "nothing planned" and for anything unreadable
};

} // namespace updraft::client
