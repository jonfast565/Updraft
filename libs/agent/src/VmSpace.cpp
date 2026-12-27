#include "updraft/agent/VmSpace.h"

namespace updraft::agent
{

std::int64_t VmSpace::total() const
{
    std::int64_t sum = 0;

    for (const auto& [name, bytes] : files)
    {
        sum += bytes;
    }

    return sum;
}

} // namespace updraft::agent
