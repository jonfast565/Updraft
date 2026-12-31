#include "updraft/vm_hosts/VmSpace.h"

namespace updraft::vm_hosts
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

} // namespace updraft::vm_hosts
