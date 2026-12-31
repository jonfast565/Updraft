#include "CodeReader.h"

#include "Codes.h"
#include "PrefixCode.h"

#include <cstddef>
#include <cstdio>
#include <vector>

namespace updraft::legacy::stuffit
{

bool CodeReader::read(Codes* codes)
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

std::uint32_t CodeReader::reversed(std::uint32_t code, int length)
{
    std::uint32_t r = 0;

    for (int i = 0; i < length; ++i)
    {
        r |= (code >> i & 1) << (length - 1 - i);
    }

    return r;
}

bool CodeReader::ready(int set, Codes* codes)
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

bool CodeReader::packed(int count, PrefixCode* code)
{
    std::vector<std::int8_t> lengths;

    int length = 0;
    while (int(lengths.size()) < count)
    {
        const auto codes = [this]
        {
            return m_in.lowBit();
        };

        const int what = m_meta.read(codes);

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

} // namespace updraft::legacy::stuffit
