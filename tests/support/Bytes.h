// +--------------------------------------------------------------------------------------------------+
// | File:        Bytes.h                                                                             |
// | Description: qToLittleEndian / qFromLittleEndian: T's bytes, least significant first, at p.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace updraft::test
{

// qToLittleEndian / qFromLittleEndian: T's bytes, least significant first, at p.
class Bytes
{
public:
    template <typename T>
    static void toLittleEndian(T v, void* p)
    {
        auto* out = static_cast<unsigned char*>(p);
        for (std::size_t i = 0; i < sizeof(T); ++i)
        {
            out[i] = static_cast<unsigned char>(std::uint64_t(v) >> (8 * i));
        }
    }

    template <typename T>
    static T fromLittleEndian(const void* p)
    {
        const auto* in = static_cast<const unsigned char*>(p);
        std::uint64_t v = 0;

        for (std::size_t i = 0; i < sizeof(T); ++i)
        {
            v |= std::uint64_t(in[i]) << (8 * i);
        }

        return static_cast<T>(v);
    }
};

} // namespace updraft::test
