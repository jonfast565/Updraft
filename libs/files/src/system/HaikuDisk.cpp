#include "HaikuDisk.h"

namespace updraft::files
{

std::unique_ptr<Disk> Disk::here(bool forOthers)
{
    return std::make_unique<HaikuDisk>(forOthers);
}

std::vector<std::string> HaikuDisk::fixed() const
{
    return { "/boot/home", "/boot/system", "/boot/trash" };
}

} // namespace updraft::files
