#pragma once
#include "updraft/lite/RandomPool.h"

#include <cstdint>

namespace updraft::win9x {

// What Windows has for random numbers. NT's own source is trusted; before it there is none that is known to be good, so there
// the numbers come from many small facts and from how long small pieces of work take.
class SystemRandom {
public:
    static void gather(lite::RandomPool &random);
    static std::uint64_t clock();   // the processor's cycle counter, or the finest one there is
};

} // namespace updraft::win9x
