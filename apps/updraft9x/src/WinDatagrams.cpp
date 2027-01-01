#include "WinDatagrams.h"

#include <utility>

namespace updraft::win9x
{

std::unique_ptr<legacy::Datagrams> WinDatagrams::open(Winsock::GoOn goOn)
{
    std::string why;
    const Library* library = Library::get(&why);

    if (!library || !library->sendto || !library->setsockopt)
    {
        return nullptr;
    }

    const SOCKET s = library->socket(AF_INET, SOCK_DGRAM, 0);

    if (s == INVALID_SOCKET)
    {
        return nullptr;
    }

    const int on = 1;

    library->setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&on), sizeof on);
    return std::unique_ptr<legacy::Datagrams>(new WinDatagrams(*library, s, std::move(goOn)));
}

bool WinDatagrams::shout(const std::string& text, int port)
{
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = INADDR_BROADCAST;
    to.sin_port = m_w.htons(static_cast<unsigned short>(port));

    return m_w.sendto(m_s, text.data(), int(text.size()), 0, reinterpret_cast<const sockaddr*>(&to), sizeof to) ==
           int(text.size());
}

std::string WinDatagrams::next(int milliseconds)
{
    for (const DWORD began = GetTickCount(); GetTickCount() - began < DWORD(milliseconds);)
    {
        fd_set ok;
        ok.fd_count = 1;
        ok.fd_array[0] = m_s;

        const timeval step{ 0, 20 * 1000 };
        const int n = m_w.select(0, &ok, nullptr, nullptr, &step);

        if (n > 0)
        {
            char text[kMost];
            const int size = m_w.recv(m_s, text, sizeof text, 0);

            return size > 0 ? std::string(text, std::size_t(size)) : std::string();
        }

        if (n < 0 || !m_goOn())
        {
            return {};
        }
    }

    return {};
}

} // namespace updraft::win9x
