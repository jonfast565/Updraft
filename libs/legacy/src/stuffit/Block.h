// +--------------------------------------------------------------------------------------------------+
// | File:        Block.h                                                                             |
// | Description: One block: the bytes as the encoder sorted them, and where the first one is.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <memory>
#include <new>

namespace updraft::legacy::stuffit
{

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
    std::uint32_t room = 0;
    std::uint32_t count = 0;
    std::uint32_t first = 0;
    bool stirred = false;
};

} // namespace updraft::legacy::stuffit
