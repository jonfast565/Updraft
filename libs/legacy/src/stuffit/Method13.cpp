// Method 13, "LZ+Huffman": https://github.com/mietek/theunarchiver/wiki/StuffItAlgorithm13
#include "Method13Tables.h"
#include "Methods.h"
#include "PrefixCode.h"

#include <algorithm>
#include <vector>

namespace updraft::legacy::stuffit
{

namespace
{

using Tables = Method13Tables;

// The three codes: bytes and lengths after a byte, the same after a copy, and how many bits a distance has.
struct Codes
{
    PrefixCode afterByte, afterCopy, distance;
};

class CodeReader
{
public:
    explicit CodeReader(PackedFork& in)
        : m_in(in)
    {}

    bool read(Codes* codes)
    {
        const unsigned head = m_in.byte();
        const int set = int(head >> 4);

        if (!m_in.ok() || set > Tables::kSets)
        {
            return false;
        }

        if (set > 0)
        {
            return ready(set - 1, codes);
        }

        for (int i = 0; i < Tables::kMeta; ++i)
        {
            if (!m_meta.add(reversed(Tables::kMetaCodes[i], Tables::kMetaLengths[i]), Tables::kMetaLengths[i], i))
            {
                return false;
            }
        }

        const bool same = head & 8;

        if (!packed(Tables::kSymbols, &codes->afterByte))
        {
            return false;
        }

        if (same)
        {
            codes->afterCopy = codes->afterByte;
        }

        return (same || packed(Tables::kSymbols, &codes->afterCopy)) && packed(int(head & 7) + 10, &codes->distance);
    }

private:
    static std::uint32_t reversed(std::uint32_t code, int length)
    {
        std::uint32_t r = 0;

        for (int i = 0; i < length; ++i)
        {
            r |= (code >> i & 1) << (length - 1 - i);
        }

        return r;
    }

    static bool ready(int set, Codes* codes)
    {
        const auto build = [](const std::uint8_t* row, int count, PrefixCode* code)
        {
            const std::vector<std::int8_t> lengths(row, row + count);
            return code->build(lengths.data(), count);
        };

        return build(Tables::kFirst[set], Tables::kSymbols, &codes->afterByte) &&
               build(Tables::kSecond[set], Tables::kSymbols, &codes->afterCopy) &&
               build(Tables::kDistance[set], Tables::kDistances[set], &codes->distance);
    }

    // A code's lengths, themselves packed: a length, a step up or down, or the last one again.
    bool packed(int count, PrefixCode* code)
    {
        std::vector<std::int8_t> lengths;

        int length = 0;
        while (int(lengths.size()) < count)
        {
            const int what = m_meta.read(
                [this]
                {
                    return m_in.lowBit();
                });

            if (what < 0 || !m_in.ok())
            {
                return false;
            }

            int again = 0;

            if (what < 31)
            {
                length = what + 1;
            }
            else if (what == 31)
            {
                length = -1; // does not occur
            }
            else if (what == 32)
            {
                ++length;
            }
            else if (what == 33)
            {
                --length;
            }
            else
            {
                again = what == 34   ? int(m_in.lowBits(1))
                        : what == 35 ? int(m_in.lowBits(3)) + 2
                                     : int(m_in.lowBits(6)) + 10;
            }

            if (length < -1 || length > 31)
            {
                return false;
            }

            lengths.insert(lengths.end(), std::size_t(again) + 1, std::int8_t(length));
        }

        return int(lengths.size()) == count && code->build(lengths.data(), count);
    }

    PackedFork& m_in;
    PrefixCode m_meta;
};

} // namespace

bool Method13::unpack(PackedFork& in, ForkWriter& out)
{
    Codes codes;

    if (!CodeReader(in).read(&codes))
    {
        return false;
    }

    const auto bit = [&in]
    {
        return in.lowBit();
    };

    const PrefixCode* now = &codes.afterByte;
    while (out.wants())
    {
        const int what = now->read(bit);

        if (what < 0 || what > 319 || !in.ok())
        {
            return false; // 320 ends the data, but some of it is missing
        }

        now = what < 256 ? &codes.afterByte : &codes.afterCopy;

        if (what < 256)
        {
            out.put(static_cast<unsigned char>(what));
            continue;
        }

        const std::uint32_t count = what < 318 ? std::uint32_t(what) - 253 : in.lowBits(what == 318 ? 10 : 15) + 65;
        const int bits = codes.distance.read(bit);

        if (bits < 0)
        {
            return false;
        }

        const std::uint32_t distance = bits == 0 ? 1 : (1u << (bits - 1)) + in.lowBits(bits - 1) + 1;

        if (!in.ok() || distance > 65536)
        {
            return false;
        }

        out.copy(distance, count);
    }

    return true;
}

} // namespace updraft::legacy::stuffit
