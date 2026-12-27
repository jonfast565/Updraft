// +--------------------------------------------------------------------------------------------------+
// | File:        SystemRandom.h                                                                      |
// | Description: What Windows has for random numbers.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/RandomPool.h"

#include <cstdint>

namespace updraft::win9x
{

// What Windows has for random numbers. NT's own source is trusted; before it there is none that is known to be good, so
// there the numbers come from many small facts and from how long small pieces of work take.
class SystemRandom
{
public:
    static void gather(legacy::RandomPool& random);
    static std::uint64_t clock(); // the processor's cycle counter, or the finest one there is
};

} // namespace updraft::win9x
