// Methods 0 to 3, from StuffIt 1.5 and earlier: https://github.com/mietek/theunarchiver/wiki/StuffItSpecs
#include "Methods.h"
#include "PrefixCode.h"

#include <vector>

namespace updraft::legacy::stuffit
{

bool Stored::unpack(PackedFork& in, ForkWriter& out)
{
    while (out.wants() && in.ok())
    {
        const unsigned c = in.byte();
        if (in.ok())
        {
            out.put(static_cast<unsigned char>(c));
        }
    }

    return in.ok();
}

bool Rle90::unpack(PackedFork& in, ForkWriter& out)
{
    constexpr unsigned kMark = 0x90;
    unsigned char last = 0;
    while (out.wants())
    {
        const unsigned c = in.byte(), count = c == kMark ? in.byte() : 0;

        if (!in.ok())
        {
            return false;
        }

        if (c == kMark && count > 0)
        {
            out.repeat(last, count - 1);
            continue;
        }

        last = static_cast<unsigned char>(c); // the mark itself is written as the mark and 0
        out.put(last);
    }

    return true;
}

namespace
{

// The words Lzw has seen: each is an earlier word and one more byte.
class LzwWords
{
public:
    static constexpr int kClear = 256, kFirst = 257, kFewestBits = 9, kMostBits = 14;

    LzwWords()
        : m_before(1 << kMostBits),
          m_last(1 << kMostBits)
    {}

    int bits() const { return m_bits; }

    void clear()
    {
        m_count = kFirst;
        m_bits = kFewestBits;
        m_previous = -1;
    }

    // Writes the word `code` stands for and learns the next one. False: there is no such word yet.
    bool take(int code, ForkWriter& out)
    {
        const bool fresh =
            code == m_count && m_previous >= 0; // the one that would be learnt now: the previous and its own first byte

        if (code == kClear || (code >= m_count && !fresh))
        {
            return false;
        }

        m_word.clear();

        if (fresh)
        {
            m_word.push_back(m_first);
        }

        int at = fresh ? m_previous : code;

        for (; at > kClear; at = m_before[std::size_t(at)])
        {
            m_word.push_back(m_last[std::size_t(at)]);
        }

        m_first = static_cast<unsigned char>(at);
        m_word.push_back(m_first);

        for (std::size_t i = m_word.size(); i-- > 0;)
        {
            out.put(m_word[i]);
        }

        if (m_previous >= 0)
        {
            learn();
        }

        m_previous = code;
        return true;
    }

private:
    void learn()
    {
        if (m_count == 1 << kMostBits)
        {
            return;
        }

        m_before[std::size_t(m_count)] = std::uint16_t(m_previous);
        m_last[std::size_t(m_count)] = m_first;

        if (++m_count == 1 << m_bits && m_bits < kMostBits)
        {
            ++m_bits;
        }
    }

    std::vector<std::uint16_t> m_before;
    std::vector<unsigned char> m_last, m_word;
    int m_count = kFirst, m_bits = kFewestBits, m_previous = -1;
    unsigned char m_first = 0;
};

} // namespace

bool Lzw::unpack(PackedFork& in, ForkWriter& out)
{
    LzwWords words;
    int codes = 0; // with this many bits; they come in groups of eight
    while (out.wants())
    {
        const int bits = words.bits();
        const int code = int(in.lowBits(bits));

        if (!in.ok())
        {
            return false;
        }

        ++codes;

        if (code == LzwWords::kClear)
        {
            for (; codes % 8 != 0; ++codes)
            {
                in.lowBits(bits);
            }

            words.clear();
        }
        else if (!words.take(code, out))
        {
            return false;
        }

        if (words.bits() != bits || code == LzwWords::kClear)
        {
            codes = 0;
        }
    }

    return true;
}

namespace
{

// The tree comes first, from the top: 0 = two branches follow, 1 = a byte follows.
class HuffmanTree
{
public:
    bool read(PackedFork& in)
    {
        std::vector<Open> open
        {
            {
                0,
                0
            }
        };

        while (!open.empty())
        {
            const Open at = open.back();
            open.pop_back();

            if (!in.ok() || at.length > kDeepest || ++m_nodes > kMostNodes)
            {
                return false;
            }

            if (in.highBit())
            {
                if (!leaf(in, at))
                {
                    return false;
                }

                continue;
            }

            open.push_back({ at.code << 1 | 1, at.length + 1 });
            open.push_back({ at.code << 1, at.length + 1 }); // this one is next
        }

        return in.ok();
    }

    int symbol(PackedFork& in) const
    {
        return m_only >= 0 ? m_only
                           : m_code.read(
                                 [&in]
                                 {
                                     return in.highBit();
                                 });
    }

private:
    struct Open
    {
        std::uint32_t code;
        int length;
    };

    static constexpr int kDeepest = 31, kMostNodes = 511;

    bool leaf(PackedFork& in, const Open& at)
    {
        int c = 0;

        for (int i = 0; i < 8; ++i)
        {
            c = c << 1 | int(in.highBit());
        }

        if (at.length == 0)
        {
            m_only = c;
            return true;
        } // the same byte all over

        return m_code.add(at.code, at.length, c);
    }

    PrefixCode m_code;
    int m_only = -1, m_nodes = 0;
};

} // namespace

bool Huffman::unpack(PackedFork& in, ForkWriter& out)
{
    HuffmanTree tree;

    if (!tree.read(in))
    {
        return false;
    }

    while (out.wants())
    {
        const int c = tree.symbol(in);

        if (c < 0 || !in.ok())
        {
            return false;
        }

        out.put(static_cast<unsigned char>(c));
    }

    return true;
}

} // namespace updraft::legacy::stuffit
