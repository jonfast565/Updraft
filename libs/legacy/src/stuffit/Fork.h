#pragma once
// One fork of a file in an archive: PackedFork hands out its packed bytes, ForkWriter takes the unpacked ones.
#include "updraft/legacy/Host.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace updraft::legacy::stuffit
{

// Bytes or single bits, never more than there are. After the end it gives zeros and ok() is false: whoever loops asks for it.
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
    std::size_t m_at = 0, m_end = 0;
    unsigned m_byte = 0;
    int m_bits = 0;
    bool m_ok = true;
};

// Remembers the last 64 KB, which methods copy from, and never writes more than the archive said there is.
class ForkWriter
{
public:
    ForkWriter(Stream* to, std::uint32_t size, const PackedFork::Tick& tick)
        : m_to(to),
          m_size(size),
          m_tick(tick),
          m_ring(kRing)
    {}

    bool wants() const { return m_count < m_size && m_written; } // false: all there, or the disk is full

    void put(unsigned char c)
    {
        if (!wants())
        {
            return;
        }

        m_ring[m_count++ % kRing] = char(c);

        if (m_count % kRing == 0)
        {
            flush(kRing);
        }
    }

    void repeat(unsigned char c, std::uint32_t times)
    {
        while (times-- > 0 && wants())
        {
            put(c);
        }
    }

    void copy(std::uint32_t distance, std::uint32_t count) // from 1 to 65536 bytes back
    {
        while (count-- > 0 && wants())
        {
            put(static_cast<unsigned char>(m_ring[(m_count - distance) % kRing]));
        }
    }

    bool finish(); // all of it came and is written

    std::uint32_t size() const { return m_size; }

    bool lacksMemory()
    {
        m_starved = true;
        return false;
    } // a method says that it cannot go on

    bool starved() const { return m_starved; }

    bool written() const { return m_written; }

    std::uint16_t crc16() const { return m_crc16; }

    static std::uint16_t crc16(std::uint16_t crc, const char* bytes, std::size_t count); // CRC-16/ARC

private:
    static constexpr std::uint32_t kRing = 65536;
    void flush(std::uint32_t count);
    Stream* m_to;
    std::uint32_t m_size, m_count = 0;
    const PackedFork::Tick& m_tick;
    std::vector<char> m_ring;
    std::uint16_t m_crc16 = 0;
    bool m_written = true, m_starved = false;
};

} // namespace updraft::legacy::stuffit
