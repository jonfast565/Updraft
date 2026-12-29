// +--------------------------------------------------------------------------------------------------+
// | File:        Arg.h                                                                               |
// | Description: The class Arg                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../boot.h"

#include <cstdint>

namespace updraft::win16
{

struct Arg
{
    enum Kind : std::uint8_t
    {
        Word,
        Long,
        Pointer
    };

    Kind kind;
    std::uint32_t value;
};

inline Arg W(std::uint32_t v)
{
    return { Arg::Word, v };
}

inline Arg W(const void* v)
{
    return { Arg::Word, reinterpret_cast<std::uint32_t>(v) };
}

inline Arg L(std::uint32_t v)
{
    return { Arg::Long, v };
}

inline Arg P(const void* v) // a small number stays one: a resource, or nothing
{
    const auto n = reinterpret_cast<std::uint32_t>(v);

    return { n < 0x10000 ? Arg::Long : Arg::Pointer, n };
}

} // namespace updraft::win16
