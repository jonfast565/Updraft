// +--------------------------------------------------------------------------------------------------+
// | File:        ForkWriter.h                                                                        |
// | Description: Remembers the last 64 KB, which methods copy from, and never writes more than the   |
// |              archive said there is.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PackedFork.h"
#include "updraft/stuffit/Stream.h"

#include <cstdint>
#include <vector>

// One fork of a file in an archive: PackedFork hands out its packed bytes, ForkWriter takes the unpacked ones.
namespace updraft::legacy::stuffit
{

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
    std::uint32_t m_size;
    std::uint32_t m_count = 0;
    const PackedFork::Tick& m_tick;
    std::vector<char> m_ring;
    std::uint16_t m_crc16 = 0;
    bool m_written = true;
    bool m_starved = false;
};

} // namespace updraft::legacy::stuffit
