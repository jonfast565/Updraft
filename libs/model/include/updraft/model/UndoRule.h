// +--------------------------------------------------------------------------------------------------+
// | File:        UndoRule.h                                                                          |
// | Description: Whether somebody at a machine may go back to an older version that its publisher    |
// |              did not release for that: only right after an update, to the version just before    |
// |              it, and never past a release that forbids it.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/model/Export.h"

#include <optional>
#include <string>

namespace updraft
{

// Whether somebody at a machine may go back to an older version that its publisher did not release for that: only right
// after an update, to the version just before it, and never past a release that forbids it. What the signed policy
// decides, and the way back after a failed health check, don't ask here. The one rule of the agent and of the clients
// for old systems.
class UPDRAFT_MODEL_EXPORT UndoRule
{
public:
    static constexpr int kHours = 72; // undo_window_hours when nobody set it

    struct Facts
    {
        base::Version from;
        base::Version to;
        std::optional<base::Version> previous; // what `from` replaced here
        bool allowed = false;                  // the release of `from` lets people go back; false when that is unknown
        std::optional<base::TimePoint> installed; // when `from` was
        int hours = kHours;                       // 0 = never
    };

    static std::string refusal(const Facts& f, base::TimePoint now); // "" = it may be undone
};

} // namespace updraft
