// +--------------------------------------------------------------------------------------------------+
// | File:        Lzw.h                                                                               |
// | Description: StuffIt's method 2: LZW as in Unix's compress, up to 14 bits.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ForkWriter.h"
#include "PackedFork.h"

namespace updraft::legacy::stuffit
{

class Lzw
{
public:
    static bool unpack(PackedFork& in, ForkWriter& out);

private:
    static void skipGroup(PackedFork& in, int codes, int bits); // what is left of it after so many codes
}; // 2: as Unix's compress, up to 14 bits

} // namespace updraft::legacy::stuffit
