// +--------------------------------------------------------------------------------------------------+
// | File:        H264Headers.h                                                                       |
// | Description: What an H.264 stream says besides its pictures, for a graphics card that encodes    |
// |              only those: Constrained Baseline, each picture made from the one before it, nothing |
// |              reordered.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "BitWriter.h"

#include <cstdint>
#include <string>

namespace updraft::desk
{

// What an H.264 stream says besides its pictures, for a graphics card that encodes only those: Constrained Baseline,
// each picture made from the one before it, nothing reordered.
class UPDRAFT_DESK_EXPORT H264Headers
{
public:
    static constexpr int kFrameNumBits = 8;
    static constexpr int kQp = 26;

    struct Bits
    {
        std::string bytes;
        std::size_t count = 0;
    }; // with start code; `count` bits of it are used

    H264Headers(int width, int height, int fps); // even

    int blocksAcross() const { return (m_width + 15) / 16; }

    int blocksDown() const { return (m_height + 15) / 16; }

    int level() const { return m_level; } // 41 is 4.1

    std::string sets() const { return sequence() + picture(); }

    // Up to where the blocks begin. `number` counts from the last key picture; `keys` tells two key pictures in a row
    // apart.
    Bits slice(bool key, std::uint32_t number, std::uint32_t keys) const;
    static void slice(BitWriter* w, bool key, std::uint32_t number, std::uint32_t keys);
    static Bits unit(int type, const BitWriter& w); // start code, kind, and the bytes nothing takes for a start code

private:
    std::string sequence() const;
    std::string picture() const;
    int m_width;
    int m_height;
    int m_level = 62;
};

} // namespace updraft::desk
