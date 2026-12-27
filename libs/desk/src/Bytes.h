// +--------------------------------------------------------------------------------------------------+
// | File:        Bytes.h                                                                             |
// | Description: Writes and takes 32-bit numbers in little-endian order.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

namespace updraft::desk
{

struct Bytes
{
    static void put32(std::string* s, std::uint32_t v)
    {
        for (int i = 0; i < 4; ++i)
        {
            *s += char(v >> (8 * i));
        }
    }

    static bool take32(std::string_view* s, std::uint32_t* v);
};

} // namespace updraft::desk
