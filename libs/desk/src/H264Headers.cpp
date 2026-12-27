#include "H264Headers.h"

#include <bit>

namespace updraft::desk
{

void BitWriter::bits(std::uint32_t value, int count)
{
    for (int i = count - 1; i >= 0; --i, ++m_bits)
    {
        if (m_bits % 8 == 0)
        {
            m_bytes.push_back('\0');
        }

        if ((value >> i) & 1)
        {
            m_bytes.back() = char(static_cast<unsigned char>(m_bytes.back()) | (0x80u >> (m_bits % 8)));
        }
    }
}

void BitWriter::ue(std::uint32_t value)
{
    const int length = std::bit_width(value + 1);
    bits(0, length - 1);
    bits(value + 1, length);
}

void BitWriter::stop()
{
    flag(true);
    align();
}

H264Headers::H264Headers(int width, int height, int fps)
    : m_width(width),
      m_height(height)
{
    struct Level
    {
        int level, blocks, blocksASecond;
    };

    static constexpr Level kLevels[] =
    {
        {
            31,
            3600,
            108'000
        },
        {
            40,
            8192,
            245'760
        },
        {
            42,
            8704,
            522'240
        },
        {
            50,
            22'080,
            589'824
        },
        {
            51,
            36'864,
            983'040
        },
        {
            52,
            36'864,
            2'073'600
        }
    };

    const int blocks = blocksAcross() * blocksDown();
    for (const Level& l : kLevels)
    {
        if (blocks > l.blocks || blocks * fps > l.blocksASecond)
        {
            continue;
        }

        m_level = l.level;
        return;
    }
}

H264Headers::Bits H264Headers::unit(int type, const BitWriter& w)
{
    std::string out("\0\0\0\1", 4);
    out.push_back(char(0x60 | type)); // every picture is one that others are made from
    std::size_t added = 0;

    int zeros = 0;
    for (const char c : w.bytes())
    {
        if (zeros >= 2 && static_cast<unsigned char>(c) <= 3)
        {
            out.push_back('\3');
            ++added;
            zeros = 0;
        }

        zeros = c == '\0' ? zeros + 1 : 0;
        out.push_back(c);
    }

    return { std::move(out), 5 * 8 + w.count() + added * 8 };
}

std::string H264Headers::sequence() const
{
    BitWriter w;
    w.bits(66, 8);   // Baseline
    w.bits(0xC0, 8); // ... Constrained
    w.bits(std::uint32_t(m_level), 8);
    w.ue(0); // its number
    w.ue(kFrameNumBits - 4);
    w.ue(2); // pictures are shown in the order they come
    w.ue(1); // one picture before is kept
    w.flag(false);
    w.ue(std::uint32_t(blocksAcross() - 1));
    w.ue(std::uint32_t(blocksDown() - 1));
    w.flag(true); // whole frames
    w.flag(true);
    const int right = (blocksAcross() * 16 - m_width) / 2, bottom = (blocksDown() * 16 - m_height) / 2;
    w.flag(right || bottom);

    if (right || bottom)
    {
        for (const int cut : { 0, right, 0, bottom })
        {
            w.ue(std::uint32_t(cut));
        }
    }

    w.flag(true); // about colours and order
    w.bits(0, 2);
    w.flag(true);
    w.bits(5, 3);  // any video format
    w.flag(false); // 16 to 235
    w.flag(true);

    for (int i = 0; i < 3; ++i)
    {
        w.bits(1, 8); // BT.709
    }

    w.bits(0, 5); // no chroma place, timing, NAL or VCL rates, or picture structure
    w.flag(true);
    w.flag(true);

    for (const std::uint32_t v : { 0u, 0u, 16u, 16u, 0u, 1u })
    {
        w.ue(v); // nothing reordered: no picture waits for another
    }

    w.stop();
    return unit(7, w).bytes;
}

std::string H264Headers::picture() const
{
    BitWriter w;
    w.ue(0);
    w.ue(0);
    w.flag(false); // CAVLC
    w.flag(false);
    w.ue(0); // one slice group
    w.ue(0);
    w.ue(0);
    w.bits(0, 3); // no weights
    w.se(kQp - 26);
    w.se(0);
    w.se(0);
    w.flag(true); // slices say how edges are smoothed
    w.bits(0, 2);
    w.stop();
    return unit(8, w).bytes;
}

H264Headers::Bits H264Headers::slice(bool key, std::uint32_t number, std::uint32_t keys) const
{
    BitWriter w;
    slice(&w, key, number, keys);
    return unit(key ? 5 : 1, w);
}

void H264Headers::slice(BitWriter* w, bool key, std::uint32_t number, std::uint32_t keys)
{
    w->ue(0);
    w->ue(key ? 7 : 5);
    w->ue(0);
    w->bits(number & ((1u << kFrameNumBits) - 1), kFrameNumBits);

    if (key)
    {
        w->ue(keys & 1);
        w->bits(0, 2);
    }
    else
    {
        w->bits(0, 3); // the usual picture before, in the usual place, the oldest goes
    }

    w->se(0);

    for (int i = 0; i < 3; ++i)
    {
        w->ue(0); // edges smoothed as usual
    }
}

} // namespace updraft::desk
