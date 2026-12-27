#include "Roll.h"

#include "MoveFinderRow.h"

#include <cstring>

namespace updraft::desk
{

std::uint64_t Roll::of(const MoveFinderRow& r, int x)
{
    Roll roll;

    for (int i = 0; i < kRun; ++i)
    {
        roll.in(r[x + i]);
    }

    return roll.h;
}

} // namespace updraft::desk
