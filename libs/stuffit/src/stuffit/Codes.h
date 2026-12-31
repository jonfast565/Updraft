// +--------------------------------------------------------------------------------------------------+
// | File:        Codes.h                                                                             |
// | Description: The three codes: bytes and lengths after a byte, the same after a copy, and how     |
// |              many bits a distance has.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PrefixCode.h"

namespace updraft::legacy::stuffit
{

// The three codes: bytes and lengths after a byte, the same after a copy, and how many bits a distance has.
struct Codes
{
    PrefixCode afterByte;
    PrefixCode afterCopy;
    PrefixCode distance;
};

} // namespace updraft::legacy::stuffit
