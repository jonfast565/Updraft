// +--------------------------------------------------------------------------------------------------+
// | File:        Rle90.h                                                                             |
// | Description: StuffIt's method 1: the byte 0x90 and a count repeat a byte.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ForkWriter.h"
#include "PackedFork.h"

namespace updraft::legacy::stuffit
{

class Rle90
{
public:
    static bool unpack(PackedFork& in, ForkWriter& out);
}; // 1: 0x90 and a count repeat a byte

} // namespace updraft::legacy::stuffit
