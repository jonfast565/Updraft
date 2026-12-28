#include "Socket.h"

#include <winsock.h> // before windows.h, which would bring Winsock 2
#include <algorithm>
#include <windows.h>

namespace updraft::win9x
{

bool Socket::connect(unsigned long address, int port, std::string* why)
{
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = address;
    to.sin_port = m_w.htons(static_cast<unsigned short>(port));

    unsigned long on = 1;
    if (m_s == INVALID_SOCKET || m_w.ioctlsocket(m_s, FIONBIO, &on) != 0)
    {
        *why = "no connection is free";

        return false;
    }

    if (m_w.connect(m_s, reinterpret_cast<const sockaddr*>(&to), sizeof to) == 0)
    {
        return true;
    }

    if (m_w.lastError() == WSAEWOULDBLOCK && ready(true))
    {
        return true;
    }

    *why = "nobody answers on port " + std::to_string(port);

    return false;
}

bool Socket::write(const char* from, std::size_t count)
{
    while (count > 0)
    {
        const int n = ready(true) ? m_w.send(m_s, from, int(std::min<std::size_t>(count, 16 * 1024)), 0) : -1;

        if (n <= 0)
        {
            return false;
        }

        from += n;
        count -= std::size_t(n);
    }

    return true;
}

bool Socket::ready(bool writing) const
{
    for (const DWORD began = GetTickCount(); GetTickCount() - began < DWORD(m_patience) * 1000;)
    {
        fd_set ok;
        fd_set bad;
        ok.fd_count = bad.fd_count = 1;
        ok.fd_array[0] = bad.fd_array[0] = m_s;

        const timeval step{ 0, 20 * 1000 };
        if (const int n =
                m_w.select(0, writing ? nullptr : &ok, writing ? &ok : nullptr, writing ? &bad : nullptr, &step);
            n != 0)
        {
            return n > 0 && ok.fd_count > 0; // `bad`: a connection that failed
        }

        if (!m_goOn())
        {
            return false;
        }
    }

    return false;
}

} // namespace updraft::win9x
