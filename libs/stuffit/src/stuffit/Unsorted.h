// +--------------------------------------------------------------------------------------------------+
// | File:        Unsorted.h                                                                          |
// | Description: Puts a block's bytes back in their first order.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Block.h"

#include <cstddef>
#include <cstdio>
#include <new>

namespace updraft::legacy::stuffit
{

// Puts a block's bytes back in their first order.
class Unsorted
{
public:
    explicit Unsorted(const Block& block);

    bool more() const { return m_count < m_block.count; }

    unsigned char next();

private:
    static const std::uint16_t kStir[256]; // how far apart the bytes are whose lowest bit the encoder turned
    const Block& m_block;
    std::uint32_t m_at;
    std::uint32_t m_stir;
    std::uint32_t m_count = 0;
    std::size_t m_stirs = 0;
};

} // namespace updraft::legacy::stuffit
