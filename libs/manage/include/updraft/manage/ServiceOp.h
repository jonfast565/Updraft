// +--------------------------------------------------------------------------------------------------+
// | File:        ServiceOp.h                                                                         |
// | Description: What can be asked of a service: start, stop, restart, enable or disable.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/Export.h"

#include <cstdint>

namespace updraft::manage
{

enum class ServiceOp : std::uint8_t
{
    Start,
    Stop,
    Restart,
    Enable,
    Disable
};

} // namespace updraft::manage
