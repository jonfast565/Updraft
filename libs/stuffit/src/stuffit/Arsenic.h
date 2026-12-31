// +--------------------------------------------------------------------------------------------------+
// | File:        Arsenic.h                                                                           |
// | Description: StuffIt's method 15, Arsenic: Burrows-Wheeler with arithmetic coding.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ForkWriter.h"
#include "PackedFork.h"

namespace updraft::legacy::stuffit
{

class Arsenic
{
public:
    static bool unpack(PackedFork& in, ForkWriter& out);
}; // 15: Burrows-Wheeler and arithmetic coding

} // namespace updraft::legacy::stuffit
