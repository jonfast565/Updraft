// +--------------------------------------------------------------------------------------------------+
// | File:        AtStart.h                                                                           |
// | Description: Whether a service starts with the system, or that this can't be switched.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/Export.h"

#include <cstdint>

namespace updraft::manage
{

enum class AtStart : std::uint8_t
{
    Unknown,
    On,
    Off,
    Fixed
}; // whether it starts with the system; Fixed: that can't be switched

} // namespace updraft::manage
