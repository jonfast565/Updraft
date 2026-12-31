// +--------------------------------------------------------------------------------------------------+
// | File:        PackedFile.h                                                                        |
// | Description: One file in a StuffIt archive: its entry, and how its resource and data forks are   |
// |              packed.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/StuffIt.h"

#include <cstdint>

namespace updraft::legacy::stuffit
{

struct PackedFile
{
    struct Fork
    {
        int method = 0;
        std::uint32_t size = 0;
        std::uint16_t crc = 0;
    };

    StuffIt::Entry entry;
    // in this order right after the header
    Fork resource;
    Fork data;
};

} // namespace updraft::legacy::stuffit
