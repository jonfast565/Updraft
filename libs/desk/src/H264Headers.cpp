#include "H264Headers.h"

#include "BitWriter.h"

#include <bit>

namespace updraft::desk
{

H264Headers::H264Headers(int width, int height, int fps)
    : m_width(width),
      m_height(height)
{
    struct Level
    {
        int level;
        int blocks;
        int blocksASecond;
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
    BitWriter writer;

    writer.bits(66, 8);   // Baseline
    writer.bits(0xC0, 8); // ... Constrained
    writer.bits(std::uint32_t(m_level), 8);
    writer.ue(0); // its number
    writer.ue(kFrameNumBits - 4);
    writer.ue(2); // pictures are shown in the order they come
    writer.ue(1); // one picture before is kept
    writer.flag(false);
    writer.ue(std::uint32_t(blocksAcross() - 1));
    writer.ue(std::uint32_t(blocksDown() - 1));
    writer.flag(true); // whole frames
    writer.flag(true);

    const int right = (blocksAcross() * 16 - m_width) / 2;
    const int bottom = (blocksDown() * 16 - m_height) / 2;

    writer.flag(right || bottom);

    if (right || bottom)
    {
        for (const int cut : { 0, right, 0, bottom })
        {
            writer.ue(std::uint32_t(cut));
        }
    }

    writer.flag(true); // about colours and order
    writer.bits(0, 2);
    writer.flag(true);
    writer.bits(5, 3);  // any video format
    writer.flag(false); // 16 to 235
    writer.flag(true);

    for (int i = 0; i < 3; ++i)
    {
        writer.bits(1, 8); // BT.709
    }

    writer.bits(0, 5); // no chroma place, timing, NAL or VCL rates, or picture structure
    writer.flag(true);
    writer.flag(true);

    for (const std::uint32_t v : { 0u, 0u, 16u, 16u, 0u, 1u })
    {
        writer.ue(v); // nothing reordered: no picture waits for another
    }

    writer.stop();
    return unit(7, writer).bytes;
}

std::string H264Headers::picture() const
{
    BitWriter writer;

    writer.ue(0);
    writer.ue(0);
    writer.flag(false); // CAVLC
    writer.flag(false);
    writer.ue(0); // one slice group
    writer.ue(0);
    writer.ue(0);
    writer.bits(0, 3); // no weights
    writer.se(kQp - 26);
    writer.se(0);
    writer.se(0);
    writer.flag(true); // slices say how edges are smoothed
    writer.bits(0, 2);
    writer.stop();
    return unit(8, writer).bytes;
}

H264Headers::Bits H264Headers::slice(bool key, std::uint32_t number, std::uint32_t keys) const
{
    BitWriter writer;

    slice(&writer, key, number, keys);
    return unit(key ? 5 : 1, writer);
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
