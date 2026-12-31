#include "SocketWaker.h"

namespace updraft::io
{

SocketWaker::SocketWaker()
{
    WSADATA wsa;

    WSAStartup(MAKEWORD(2, 2), &wsa);

    SOCKET result = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int len = sizeof address;

    ::bind(result, reinterpret_cast<sockaddr*>(&address), sizeof address);
    ::getsockname(result, reinterpret_cast<sockaddr*>(&address), &len);
    ::connect(result, reinterpret_cast<sockaddr*>(&address), sizeof address);

    u_long nb = 1;

    ioctlsocket(result, FIONBIO, &nb);
    m_read = m_write = int(result);
}

SocketWaker::~SocketWaker()
{
    ::closesocket(SOCKET(m_read));
    WSACleanup();
}

void SocketWaker::wake() const
{
    const char b = 1;

    ::send(SOCKET(m_write), &b, 1, 0);
}

void SocketWaker::drain() const
{
    char buf[64];
    while (::recv(SOCKET(m_read), buf, sizeof buf, 0) > 0)
    {
    }
}

int SocketWaker::poll(PollFd* fds, std::size_t n, int timeout) const
{
    return WSAPoll(fds, ULONG(n), timeout);
}

} // namespace updraft::io
