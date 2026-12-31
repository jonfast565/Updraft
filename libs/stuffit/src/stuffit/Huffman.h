// +--------------------------------------------------------------------------------------------------+
// | File:        Huffman.h                                                                           |
// | Description: StuffIt's method 3: Huffman coding.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ForkWriter.h"
#include "PackedFork.h"

namespace updraft::legacy::stuffit
{

class Huffman
{
public:
    static bool unpack(PackedFork& in, ForkWriter& out);
}; // 3

} // namespace updraft::legacy::stuffit
