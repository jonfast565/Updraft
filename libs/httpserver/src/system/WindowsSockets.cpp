#include "WindowsSockets.h"

#include <system_error>

namespace updraft::http
{

void WindowsSockets::prepare(int fd) const
{
    u_long nb = 1;

    ioctlsocket(SOCKET(fd), FIONBIO, &nb);

    // a program started from here would otherwise get the socket too, and keep the port busy after this one stops
    SetHandleInformation(HANDLE(SOCKET(fd)), HANDLE_FLAG_INHERIT, 0);
}

bool WindowsSockets::wouldBlock() const
{
    return WSAGetLastError() == WSAEWOULDBLOCK;
}

std::string WindowsSockets::lastError() const
{
    return std::system_category().message(WSAGetLastError());
}

// Windows refuses an exclusive port while a connection of the program that had it before is still closing, as after a
// restart of the server; that is over in seconds.
bool WindowsSockets::bindTo(int fd, const addrinfo& where) const
{
    for (int tries = 0; tries < 20; ++tries)
    {
        if (::bind(fd, where.ai_addr, socklen_t(where.ai_addrlen)) == 0)
        {
            return true;
        }

        if (WSAGetLastError() != WSAEADDRINUSE)
        {
            return false;
        }

        Sleep(250);
    }

    return false;
}

void WindowsSockets::shutdownWrite(int fd) const
{
    ::shutdown(SOCKET(fd), SD_SEND);
}

void WindowsSockets::close(int fd) const
{
    ::closesocket(SOCKET(fd));
}

} // namespace updraft::http
