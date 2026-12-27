#include "Tcp.h"

#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

namespace updraft::macosx
{

namespace
{

// A socket that never blocks for longer than it should.
class Socket : public legacy::Stream
{
public:
    Socket(int family, int patience)
        : m_s(socket(family, SOCK_STREAM, 0)),
          m_patience(patience)
    {
        const int on = 1;

        if (m_s < 0)
        {
            return;
        }

        setsockopt(m_s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
        fcntl(m_s, F_SETFD, FD_CLOEXEC);
        fcntl(m_s, F_SETFL, O_NONBLOCK);
    }

    ~Socket() override
    {
        if (m_s >= 0)
        {
            close(m_s);
        }
    }

    bool connect(const addrinfo& to)
    {
        if (m_s < 0 || m_s >= FD_SETSIZE)
        {
            return false;
        }

        if (::connect(m_s, to.ai_addr, to.ai_addrlen) == 0)
        {
            return true;
        }

        int failed = 0;
        socklen_t size = sizeof failed;
        return errno == EINPROGRESS && ready(true) && getsockopt(m_s, SOL_SOCKET, SO_ERROR, &failed, &size) == 0 &&
               failed == 0;
    }

    std::ptrdiff_t read(char* to, std::size_t max) override { return ready(false) ? recv(m_s, to, max, 0) : -1; }

    bool write(const char* from, std::size_t count) override
    {
        while (count > 0)
        {
            const ssize_t n = ready(true) ? send(m_s, from, count, 0) : -1;

            if (n <= 0)
            {
                return false;
            }

            from += n;
            count -= std::size_t(n);
        }

        return true;
    }

    bool finish() override { return true; }

private:
    bool ready(bool writing) const
    {
        fd_set set;
        FD_ZERO(&set);
        FD_SET(m_s, &set);
        timeval limit = { m_patience, 0 };
        return select(m_s + 1, writing ? nullptr : &set, writing ? &set : nullptr, nullptr, &limit) > 0;
    }

    int m_s, m_patience;
};

} // namespace

std::unique_ptr<legacy::Stream> Tcp::connect(const std::string& server, int port, int patience, std::string* why)
{
    addrinfo hints = {}, *found = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    if (getaddrinfo(server.c_str(), std::to_string(port).c_str(), &hints, &found) != 0)
    {
        *why = "that name is not known";
        return nullptr;
    }

    std::unique_ptr<Socket> s;

    for (const addrinfo* a = found; a; a = a->ai_next)
    { // a name may have several addresses
        s = std::make_unique<Socket>(a->ai_family, patience);

        if (s->connect(*a))
        {
            break;
        }

        s.reset();
    }

    freeaddrinfo(found);

    if (!s)
    {
        *why = "nobody answers on port " + std::to_string(port);
    }

    return s;
}

} // namespace updraft::macosx
