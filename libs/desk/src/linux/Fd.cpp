#include "Fd.h"

#include <poll.h>
#include <unistd.h>

namespace updraft::desk
{

void Fd::reset()
{
    if (m_fd >= 0)
    {
        ::close(m_fd);
    }

    m_fd = -1;
}

} // namespace updraft::desk
