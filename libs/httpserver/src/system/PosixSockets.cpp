#include "PosixSockets.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace updraft::http
{

void PosixSockets::prepare(int fd) const
{
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);

#ifdef SO_NOSIGPIPE
    const int one = 1;

    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one); // macOS; Linux passes MSG_NOSIGNAL to send()
#endif
}

bool PosixSockets::wouldBlock() const
{
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
}

std::string PosixSockets::lastError() const
{
    return std::strerror(errno);
}

bool PosixSockets::bindTo(int fd, const addrinfo& where) const
{
    return ::bind(fd, where.ai_addr, socklen_t(where.ai_addrlen)) == 0;
}

void PosixSockets::shutdownWrite(int fd) const
{
    ::shutdown(fd, SHUT_WR);
}

void PosixSockets::close(int fd) const
{
    ::close(fd);
}

int PosixSockets::sendFlags() const
{
#ifdef MSG_NOSIGNAL
    return MSG_NOSIGNAL;
#else
    return 0; // macOS: prepare() said so for the socket
#endif
}

} // namespace updraft::http
