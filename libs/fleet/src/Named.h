// +--------------------------------------------------------------------------------------------------+
// | File:        Named.h                                                                             |
// | Description: A key's name and its USB HID usage number.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>

namespace updraft::fleet
{

struct Named
{
    const char* name;
    std::uint16_t usage;
};

} // namespace updraft::fleet
