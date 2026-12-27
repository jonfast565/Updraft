// +--------------------------------------------------------------------------------------------------+
// | File:        ServiceState.h                                                                      |
// | Description: Whether a service is running, stopped, failed, on its way or finished.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/Export.h"

#include <cstdint>

namespace updraft::manage
{

enum class ServiceState : std::uint8_t
{
    Unknown,
    Running,
    Stopped,
    Failed,
    Busy,
    Finished
}; // Busy: on its way; Finished: it did what it is for and ended

} // namespace updraft::manage
