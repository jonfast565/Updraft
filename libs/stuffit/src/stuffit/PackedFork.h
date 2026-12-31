// +--------------------------------------------------------------------------------------------------+
// | File:        PackedFork.h                                                                        |
// | Description: Bytes or single bits, never more than there are.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Stream.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace updraft::legacy::stuffit
{

// Bytes or single bits, never more than there are. After the end it gives zeros and ok() is false: whoever loops asks
// for it.
class PackedFork
{
public:
    using Tick = std::function<void()>; // called now and then: a window may want to show that work goes on
    PackedFork(Stream& from, std::uint32_t size, const Tick& tick);

    bool ok() const { return m_ok; }

    std::uint32_t left() const { return m_left + std::uint32_t(m_end - m_at); }

    unsigned byte();
    unsigned lowBit();                // a byte's lowest bit first
    unsigned highBit();               // a byte's highest bit first
    std::uint32_t lowBits(int count); // the first one is the lowest

    void nextByte() { m_bits = 0; } // forget the rest of this one

    bool skipRest(); // to the end of the fork

private:
    bool fill();
    Stream& m_from;
    const Tick& m_tick;
    std::uint32_t m_left; // not read yet
    std::vector<char> m_block;
    std::size_t m_at = 0;
    std::size_t m_end = 0;
    unsigned m_byte = 0;
    int m_bits = 0;
    bool m_ok = true;
};

} // namespace updraft::legacy::stuffit
