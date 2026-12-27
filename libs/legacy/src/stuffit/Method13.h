// +--------------------------------------------------------------------------------------------------+
// | File:        Method13.h                                                                          |
// | Description: StuffIt's method 13: copies from the last 64 KB, coded with three Huffman codes.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ForkWriter.h"
#include "PackedFork.h"

// StuffIt's ways to pack a fork. Each unpacks until the writer has all of it; false = the packed bytes make no sense.
namespace updraft::legacy::stuffit
{

class Method13
{
public:
    static bool unpack(PackedFork& in, ForkWriter& out);
}; // 13: copies within 64 KB, three Huffman codes

} // namespace updraft::legacy::stuffit
