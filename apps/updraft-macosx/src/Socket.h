// +--------------------------------------------------------------------------------------------------+
// | File:        Socket.h                                                                            |
// | Description: A socket that never blocks for longer than it should.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Stream.h"

#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

namespace updraft::macosx
{

// A socket that never blocks for longer than it should.
class Socket : public legacy::Stream
{
public:
    Socket(int family, int patience);

    ~Socket() override
    {
        if (m_s >= 0)
        {
            close(m_s);
        }
    }

    bool connect(const addrinfo& to);

    std::ptrdiff_t read(char* to, std::size_t max) override { return ready(false) ? recv(m_s, to, max, 0) : -1; }

    bool write(const char* from, std::size_t count) override;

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

    int m_s;
    int m_patience;
};

} // namespace updraft::macosx
