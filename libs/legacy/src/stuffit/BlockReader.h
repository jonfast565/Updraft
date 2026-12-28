// +--------------------------------------------------------------------------------------------------+
// | File:        BlockReader.h                                                                       |
// | Description: Reads the blocks of StuffIt's Arsenic method one after another.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ArithmeticDecoder.h"
#include "Block.h"
#include "Model.h"

#include <algorithm>
#include <array>
#include <new>

namespace updraft::legacy::stuffit
{

class BlockReader
{
public:
    explicit BlockReader(PackedFork& in)
        : m_decoder(in)
    {}

    bool start();

    std::uint32_t blockSize() const { return 1u << m_sizeBits; }

    bool more() const { return !m_last; }

    bool next(Block* block);

private:
    static constexpr int kEnd = 10;

    bool fill(Block* block);

    // How often the last byte comes again, in digits 1 and 2, the lowest first. `kind` is the first one, then what
    // follows them.
    bool repeats(int* kind, std::uint32_t* times, std::uint32_t most);

    unsigned char recent(std::size_t index) // the index-th last different byte becomes the last one
    {
        const unsigned char c = m_recent[index];

        std::copy_backward(m_recent.begin(), m_recent.begin() + std::ptrdiff_t(index),
                           m_recent.begin() + std::ptrdiff_t(index) + 1);
        return m_recent[0] = c;
    }

    ArithmeticDecoder m_decoder;
    Model m_plain
    {
        2,
        1,
        256
    };
    Model m_kind
    {
        11,
        8,
        1024
    };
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

} // namespace updraft::legacy::stuffit
