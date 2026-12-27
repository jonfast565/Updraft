// +--------------------------------------------------------------------------------------------------+
// | File:        TaskRun.h                                                                           |
// | Description: The id of one run of a scheduled task: "<command id>.<slot>", the same however      |
// |              often it is worked out.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/fleet/Export.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace updraft::fleet
{

// The id of one run of a scheduled task: "<command id>.<slot>", the same however often it is worked out.
class UPDRAFT_FLEET_EXPORT TaskRun
{
public:
    static constexpr std::size_t kMaxTaskId = 47; // with the slot it is still a command id
    static std::string id(std::string_view task, base::TimePoint slot);
    static std::string taskOf(std::string_view id); // "" when it is not the id of a run
};

} // namespace updraft::fleet
