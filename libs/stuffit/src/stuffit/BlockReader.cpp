#include "BlockReader.h"

#include "Block.h"
#include "Model.h"

#include <algorithm>
#include <new>

namespace updraft::legacy::stuffit
{

bool BlockReader::start()
{
    if (m_decoder.bits(m_plain, 8) != 'A' || m_decoder.bits(m_plain, 8) != 's')
    {
        return false;
    }

    m_sizeBits = int(m_decoder.bits(m_plain, 4)) + 9;
    m_last = m_decoder.bits(m_plain, 1) != 0;
    return m_decoder.ok();
}

bool BlockReader::next(Block* block)
{
    block->stirred = m_decoder.bits(m_plain, 1) != 0;
    block->first = m_decoder.bits(m_plain, m_sizeBits);

    if (!fill(block) || (block->count > 0 && block->first >= block->count))
    {
        return false;
    }

    m_last =
        m_decoder.bits(m_plain, 1) != 0; // a checksum follows the last one; the archive's own readers leave it out too
    return m_decoder.ok();
}

bool BlockReader::fill(Block* block)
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

        const bool again = kind < 2; // repeats() goes on to the next one

        if (again && !repeats(&kind, &times, block->room))
        {
            return false;
        }

        if (!again)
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

bool BlockReader::repeats(int* kind, std::uint32_t* times, std::uint32_t most)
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

} // namespace updraft::legacy::stuffit
