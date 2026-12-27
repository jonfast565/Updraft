// +--------------------------------------------------------------------------------------------------+
// | File:        JobRecord.h                                                                         |
// | Description: An install, update, rollback or uninstall as the state database keeps it, from      |
// |              start to outcome.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/state/Export.h"

#include <chrono>
#include <optional>
#include <string>

namespace updraft
{

struct UPDRAFT_STATE_EXPORT JobRecord
{
    int id = 0;
    std::string product;
    std::string kind; // install | update | rollback | uninstall
    std::string fromVer;
    std::string toVer;
    std::string state; // running | succeeded | failed | rolledback
    double progress = 0;
    std::string phase;
    std::string error;
    std::optional<base::TimePoint> started;
    std::optional<base::TimePoint> finished; // empty while running

    double seconds() const
    {
        return started && finished ? std::chrono::duration<double>(*finished - *started).count() : -1;
    }
};

} // namespace updraft
