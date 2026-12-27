// +--------------------------------------------------------------------------------------------------+
// | File:        Reader.h                                                                            |
// | Description: Numbers of a file nobody checked; `ok` turns false for good when one lies past its  |
// |              end.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <string_view>

namespace updraft::pictures
{

// Numbers of a file nobody checked; `ok` turns false for good when one lies past its end.
struct Reader
{
    std::string_view data;
    bool ok = true;

    std::uint32_t number(std::uint64_t at, unsigned size, bool big);

    std::uint32_t u8(std::uint64_t at) { return number(at, 1, false); }

    std::uint32_t u16(std::uint64_t at) { return number(at, 2, false); }

    std::uint32_t u32(std::uint64_t at) { return number(at, 4, false); }
};

} // namespace updraft::pictures
