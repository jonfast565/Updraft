#include "PipeWaker.h"

#include <cerrno>
#include <fcntl.h>
#include <stdexcept>
#include <unistd.h>

namespace updraft::io
{

PipeWaker::PipeWaker()
{
    int fds[2];

    if (::pipe(fds) != 0)
    {
        throw std::runtime_error("cannot create the event loop's wake pipe");
    }

    for (int fd : fds)
    {
        ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
        ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    }

    m_read = fds[0];
    m_write = fds[1];
}

PipeWaker::~PipeWaker()
{
    ::close(m_read);
    ::close(m_write);
}

void PipeWaker::wake() const
{
    const char b = 1;

    [[maybe_unused]] const auto n = ::write(m_write, &b, 1); // a full pipe already wakes the loop
}

void PipeWaker::drain() const
{
    char buf[64];
    while (::read(m_read, buf, sizeof buf) > 0)
    {
    }
}

int PipeWaker::poll(PollFd* fds, std::size_t n, int timeout) const
{
    return ::poll(fds, nfds_t(n), timeout);
}

} // namespace updraft::io
