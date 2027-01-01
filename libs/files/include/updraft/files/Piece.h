// +--------------------------------------------------------------------------------------------------+
// | File:        Piece.h                                                                             |
// | Description: A part of one file on its way.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <string>

namespace updraft::files
{

// A part of one file on its way. Pieces of a file come in order, and the last one carries the hash of all of it.
struct Piece
{
    static constexpr std::size_t kMost = 128 * 1024;

    std::uint32_t item = 0;
    std::string bytes;
    bool last = false;
    std::string code;   // why this file can't be had, with the last one; "" = it can
    std::string sha256; // raw, with the last one; "" = whoever brings it has checked it
};

} // namespace updraft::files
