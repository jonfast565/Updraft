#include "Disk.h"
#ifdef _WIN32
#include "WindowsDisk.h"
#else
#include "PosixDisk.h"
#endif

namespace updraft::uds
{

const Disk& Disk::here()
{
#ifdef _WIN32
    static const WindowsDisk disk;
#else
    static const PosixDisk disk;
#endif

    return disk;
}

} // namespace updraft::uds
