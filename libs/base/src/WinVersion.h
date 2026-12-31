// +--------------------------------------------------------------------------------------------------+
// | File:        WinVersion.h                                                                        |
// | Description: Windows: the version and build of the system, and whether it is a workstation.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>

namespace updraft::base
{

// Windows: the version and build of the system, and whether it is a workstation.
struct WinVersion
{
    std::uint32_t major = 0;
    std::uint32_t minor = 0;
    std::uint32_t build = 0;
    bool workstation = true;
};

} // namespace updraft::base
