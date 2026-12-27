// +--------------------------------------------------------------------------------------------------+
// | File:        EventRecord.h                                                                       |
// | Description: One line of the state database's event log: time, level, product and message.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/state/Export.h"

#include <optional>
#include <string>

namespace updraft
{

struct UPDRAFT_STATE_EXPORT EventRecord
{
    std::optional<base::TimePoint> ts;
    std::string level;
    std::string product;
    std::string message;
};

} // namespace updraft
