// +--------------------------------------------------------------------------------------------------+
// | File:        Stored.h                                                                            |
// | Description: StuffIt's method 0: bytes that are not compressed.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ForkWriter.h"
#include "PackedFork.h"

namespace updraft::legacy::stuffit
{

class Stored
{
public:
    static bool unpack(PackedFork& in, ForkWriter& out);
}; // method 0

} // namespace updraft::legacy::stuffit
