#pragma once
#include "updraft/desk/Types.h"

#include <cstdint>
#include <string>

namespace updraft::desk {

// Writes a stream bit by bit, the way H.264 (7.2, 9.1) does.
class UPDRAFT_DESK_EXPORT BitWriter {
public:
    void bits(std::uint32_t value, int count);
    void flag(bool on) { bits(on, 1); }
    void ue(std::uint32_t value);                 // Exp-Golomb
    void se(int value) { ue(value > 0 ? std::uint32_t(value) * 2 - 1 : std::uint32_t(-value) * 2); }
    void stop();                                  // the 1 that ends a unit, and zeros up to a whole byte
    void align() { while (m_bits % 8) flag(false); }
    std::size_t count() const { return m_bits; }
    const std::string &bytes() const { return m_bytes; }

private:
    std::string m_bytes;
    std::size_t m_bits = 0;
};

// What an H.264 stream says besides its pictures, for a graphics card that encodes only those: Constrained Baseline, each picture made from the
// one before it, nothing reordered.
class UPDRAFT_DESK_EXPORT H264Headers {
public:
    static constexpr int kFrameNumBits = 8;
    static constexpr int kQp = 26;
    struct Bits { std::string bytes; std::size_t count = 0; };   // with start code; `count` bits of it are used

    H264Headers(int width, int height, int fps);                 // even
    int blocksAcross() const { return (m_width + 15) / 16; }
    int blocksDown() const { return (m_height + 15) / 16; }
    int level() const { return m_level; }                        // 41 is 4.1
    std::string sets() const { return sequence() + picture(); }
    // Up to where the blocks begin. `number` counts from the last key picture; `keys` tells two key pictures in a row apart.
    Bits slice(bool key, std::uint32_t number, std::uint32_t keys) const;
    static void slice(BitWriter *w, bool key, std::uint32_t number, std::uint32_t keys);
    static Bits unit(int type, const BitWriter &w);              // start code, kind, and the bytes nothing takes for a start code

private:
    std::string sequence() const;
    std::string picture() const;
    int m_width, m_height, m_level = 62;
};

} // namespace updraft::desk
