// Method 15: https://github.com/idolpx/munbox/blob/main/docs/internals/sit15.md and http://www.russotto.net/arseniccomp.html
#include "Methods.h"

#include <algorithm>
#include <array>
#include <memory>
#include <new>
#include <vector>

namespace updraft::legacy::stuffit
{

namespace
{

// How often each symbol came so far.
class Model
{
public:
    Model(int symbols, int step, int limit)
        : m_counts(std::size_t(symbols), step),
          m_step(step),
          m_limit(limit),
          m_total(symbols * step)
    {}

    void reset()
    {
        std::fill(m_counts.begin(), m_counts.end(), m_step);
        m_total = int(m_counts.size()) * m_step;
    }

private:
    friend class ArithmeticDecoder;

    void count(std::size_t symbol)
    {
        m_counts[symbol] += m_step;

        if ((m_total += m_step) <= m_limit)
        {
            return;
        }

        m_total = 0;

        for (int& c : m_counts)
        {
            m_total += c = (c + 1) / 2;
        }
    }

    std::vector<int> m_counts;
    int m_step, m_limit, m_total;
};

class ArithmeticDecoder
{
public:
    explicit ArithmeticDecoder(PackedFork& in)
        : m_in(in)
    {
        for (int i = 0; i < kBits; ++i)
        {
            m_code = m_code << 1 | in.highBit();
        }
    }

    bool ok() const { return m_in.ok(); }

    int symbol(Model& m)
    {
        const std::uint32_t part = m_range / std::uint32_t(m.m_total), wanted = m_code / part;
        std::uint32_t below = 0;
        std::size_t s = 0;

        for (; s + 1 < m.m_counts.size() && below + std::uint32_t(m.m_counts[s]) <= wanted; ++s)
        {
            below += std::uint32_t(m.m_counts[s]);
        }

        m_code -= part * below;
        m_range = s + 1 == m.m_counts.size() ? m_range - part * below : part * std::uint32_t(m.m_counts[s]);

        for (; m_range <= kHalf; m_range <<= 1)
        {
            m_code = m_code << 1 | m_in.highBit();
        }

        m.count(s);
        return int(s);
    }

    std::uint32_t bits(Model& m, int count) // the first one is the lowest
    {
        std::uint32_t v = 0;

        for (int i = 0; i < count; ++i)
        {
            v |= std::uint32_t(symbol(m)) << i;
        }

        return v;
    }

private:
    static constexpr int kBits = 26;
    static constexpr std::uint32_t kHalf = 1u << (kBits - 2);
    PackedFork& m_in;
    std::uint32_t m_range = kHalf << 1, m_code = 0;
};

// One block: the bytes as the encoder sorted them, and where the first one is. Blocks can be larger than an old Mac's
// memory, so room is asked for once, and only as much as the file can need.
struct Block
{
    bool reserve(std::uint32_t size)
    {
        bytes.reset(new (std::nothrow) unsigned char[size]);
        next.reset(new (std::nothrow) std::uint32_t[size]);
        room = size;
        return bytes && next;
    }

    std::unique_ptr<unsigned char[]> bytes;
    std::unique_ptr<std::uint32_t[]> next; // for Unsorted
    std::uint32_t room = 0, count = 0, first = 0;
    bool stirred = false;
};

class BlockReader
{
public:
    explicit BlockReader(PackedFork& in)
        : m_decoder(in)
    {}

    bool start()
    {
        if (m_decoder.bits(m_plain, 8) != 'A' || m_decoder.bits(m_plain, 8) != 's')
        {
            return false;
        }

        m_sizeBits = int(m_decoder.bits(m_plain, 4)) + 9;
        m_last = m_decoder.bits(m_plain, 1) != 0;
        return m_decoder.ok();
    }

    std::uint32_t blockSize() const { return 1u << m_sizeBits; }

    bool more() const { return !m_last; }

    bool next(Block* block)
    {
        block->stirred = m_decoder.bits(m_plain, 1) != 0;
        block->first = m_decoder.bits(m_plain, m_sizeBits);

        if (!fill(block) || (block->count > 0 && block->first >= block->count))
        {
            return false;
        }

        m_last = m_decoder.bits(m_plain, 1) !=
                 0; // a checksum follows the last one; the archive's own readers leave it out too
        return m_decoder.ok();
    }

private:
    static constexpr int kEnd = 10;

    bool fill(Block* block)
    {
        block->count = 0;

        for (int i = 0; i < 256; ++i)
        {
            m_recent[std::size_t(i)] = static_cast<unsigned char>(i);
        }

        m_kind.reset();

        for (Model& m : m_groups)
        {
            m.reset();
        }

        for (int kind = m_decoder.symbol(m_kind); kind != kEnd;)
        {
            std::uint32_t times = 1;
            std::size_t index = 0;

            if (kind < 2)
            {
                if (!repeats(&kind, &times, block->room))
                {
                    return false;
                }
            }
            else
            {
                index = kind == 2 ? 1
                                  : (std::size_t(1) << (kind - 2)) +
                                        std::size_t(m_decoder.symbol(m_groups[std::size_t(kind - 3)]));
                kind = m_decoder.symbol(m_kind);
            }

            if (!m_decoder.ok() || times > block->room - block->count)
            {
                return false;
            }

            std::fill_n(block->bytes.get() + block->count, times, recent(index));
            block->count += times;
        }

        return m_decoder.ok();
    }

    // How often the last byte comes again, in digits 1 and 2, the lowest first. `kind` is the first one, then what follows them.
    bool repeats(int* kind, std::uint32_t* times, std::uint32_t most)
    {
        *times = 0;
        for (std::uint32_t weight = 1; *kind < 2; weight *= 2)
        {
            *times += weight * std::uint32_t(*kind + 1);

            if (*times > most || !m_decoder.ok())
            {
                return false;
            }

            *kind = m_decoder.symbol(m_kind);
        }

        return true;
    }

    unsigned char recent(std::size_t index) // the index-th last different byte becomes the last one
    {
        const unsigned char c = m_recent[index];
        std::copy_backward(m_recent.begin(), m_recent.begin() + std::ptrdiff_t(index),
                           m_recent.begin() + std::ptrdiff_t(index) + 1);
        return m_recent[0] = c;
    }

    ArithmeticDecoder m_decoder;
    Model m_plain{ 2, 1, 256 }, m_kind{ 11, 8, 1024 };
    std::array<Model, 7> m_groups
    {
        Model
        {
            2,
            8,
            1024
        },
        Model
        {
            4,
            4,
            1024
        },
        Model
        {
            8,
            4,
            1024
        },
        Model
        {
            16,
            4,
            1024
        },
        Model
        {
            32,
            2,
            1024
        },
        Model
        {
            64,
            2,
            1024
        },
        Model
        {
            128,
            1,
            1024
        }
    };
    std::array<unsigned char, 256> m_recent{};
    int m_sizeBits = 0;
    bool m_last = false;
};

// Puts a block's bytes back in their first order.
class Unsorted
{
public:
    explicit Unsorted(const Block& block)
        : m_block(block),
          m_at(block.first),
          m_stir(kStir[0])
    {
        std::array<std::uint32_t, 257> starts{};

        for (std::uint32_t i = 0; i < block.count; ++i)
        {
            ++starts[std::size_t(block.bytes[i]) + 1];
        }

        for (std::size_t c = 1; c < starts.size(); ++c)
        {
            starts[c] += starts[c - 1];
        }

        for (std::uint32_t i = 0; i < block.count; ++i)
        {
            block.next[starts[block.bytes[i]]++] = i;
        }
    }

    bool more() const { return m_count < m_block.count; }

    unsigned char next()
    {
        m_at = m_block.next[m_at];
        unsigned char c = m_block.bytes[m_at];

        if (m_block.stirred && m_count == m_stir)
        {
            c ^= 1;
            m_stir += kStir[m_stirs = (m_stirs + 1) & 255];
        }

        ++m_count;
        return c;
    }

private:
    static const std::uint16_t kStir[256]; // how far apart the bytes are whose lowest bit the encoder turned
    const Block& m_block;
    std::uint32_t m_at, m_stir;
    std::uint32_t m_count = 0;
    std::size_t m_stirs = 0;
};

const std::uint16_t Unsorted::kStir[256] =
{
    0xee, 0x56, 0xf8, 0xc3, 0x9d, 0x9f, 0xae, 0x2c, 0xad, 0xcd, 0x24, 0x9d, 0xa6, 0x101, 0x18, 0xb9, 0xa1, 0x82, 0x75,
    0xe9, 0x9f, 0x55, 0x66, 0x6a, 0x86, 0x71, 0xdc, 0x84, 0x56, 0x96, 0x56, 0xa1, 0x84, 0x78, 0xb7, 0x32, 0x6a, 0x3,
    0xe3, 0x2, 0x11, 0x101, 0x8, 0x44, 0x83, 0x100, 0x43, 0xe3, 0x1c, 0xf0, 0x86, 0x6a, 0x6b, 0xf, 0x3, 0x2d, 0x86,
    0x17, 0x7b, 0x10, 0xf6, 0x80, 0x78, 0x7a, 0xa1, 0xe1, 0xef, 0x8c, 0xf6, 0x87, 0x4b, 0xa7, 0xe2, 0x77, 0xfa, 0xb8,
    0x81, 0xee, 0x77, 0xc0, 0x9d, 0x29, 0x20, 0x27, 0x71, 0x12, 0xe0, 0x6b, 0xd1, 0x7c, 0xa, 0x89, 0x7d, 0x87, 0xc4,
    0x101, 0xc1, 0x31, 0xaf, 0x38, 0x3, 0x68, 0x1b, 0x76, 0x79, 0x3f, 0xdb, 0xc7, 0x1b, 0x36, 0x7b, 0xe2, 0x63, 0x81,
    0xee, 0xc, 0x63, 0x8b, 0x78, 0x38, 0x97, 0x9b, 0xd7, 0x8f, 0xdd, 0xf2, 0xa3, 0x77, 0x8c, 0xc3, 0x39, 0x20, 0xb3,
    0x12, 0x11, 0xe, 0x17, 0x42, 0x80, 0x2c, 0xc4, 0x92, 0x59, 0xc8, 0xdb, 0x40, 0x76, 0x64, 0xb4, 0x55, 0x1a, 0x9e,
    0xfe, 0x5f, 0x6, 0x3c, 0x41, 0xef, 0xd4, 0xaa, 0x98, 0x29, 0xcd, 0x1f, 0x2, 0xa8, 0x87, 0xd2, 0xa0, 0x93, 0x98,
    0xef, 0xc, 0x43, 0xed, 0x9d, 0xc2, 0xeb, 0x81, 0xe9, 0x64, 0x23, 0x68, 0x1e, 0x25, 0x57, 0xde, 0x9a, 0xcf, 0x7f,
    0xe5, 0xba, 0x41, 0xea, 0xea, 0x36, 0x1a, 0x28, 0x79, 0x20, 0x5e, 0x18, 0x4e, 0x7c, 0x8e, 0x58, 0x7a, 0xef, 0x91,
    0x2, 0x93, 0xbb, 0x56, 0xa1, 0x49, 0x1b, 0x79, 0x92, 0xf3, 0x58, 0x4f, 0x52, 0x9c, 0x2, 0x77, 0xaf, 0x2a, 0x8f,
    0x49, 0xd0, 0x99, 0x4d, 0x98, 0x101, 0x60, 0x93, 0x100, 0x75, 0x31, 0xce, 0x49, 0x20, 0x56, 0x57, 0xe2, 0xf5, 0x26,
    0x2b, 0x8a, 0xbf, 0xde, 0xd0, 0x83, 0x34, 0xf4, 0x17,
};

// Four equal bytes are followed by how many more of them there were.
class Runs
{
public:
    void put(unsigned char c, ForkWriter& out)
    {
        if (m_same == 4)
        {
            out.repeat(m_last, c);
            m_same = 0;
            return;
        }

        m_same = m_same > 0 && c == m_last ? m_same + 1 : 1;
        m_last = c;
        out.put(c);
    }

private:
    unsigned char m_last = 0;
    int m_same = 0;
};

} // namespace

bool Arsenic::unpack(PackedFork& in, ForkWriter& out)
{
    BlockReader blocks(in);

    if (!blocks.start())
    {
        return false;
    }

    Block block;

    const std::uint64_t most = std::uint64_t(out.size()) + out.size() / 4 + 1; // Runs can make four bytes five
    if (!block.reserve(std::uint32_t(std::min<std::uint64_t>(most, blocks.blockSize()))))
    {
        return out.lacksMemory();
    }

    Runs runs;
    while (out.wants())
    {
        if (!blocks.more() || !blocks.next(&block))
        {
            return false;
        }

        for (Unsorted bytes(block); bytes.more() && out.wants();)
        {
            runs.put(bytes.next(), out);
        }
    }

    return true;
}

} // namespace updraft::legacy::stuffit
