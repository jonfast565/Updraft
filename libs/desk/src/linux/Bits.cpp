#include "Bits.h"

#include <cerrno>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace updraft::desk
{

bool Bits::any() const
{
    for (const unsigned long w : words)
    {
        if (w)
        {
            return true;
        }
    }

    return false;
}

} // namespace updraft::desk
