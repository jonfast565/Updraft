// +--------------------------------------------------------------------------------------------------+
// | File:        PairedLine.h                                                                        |
// | Description: One end of the line between the client and its helper in the person's session.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Stream.h"

#include <cerrno>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

namespace updraft::macosx
{

// One end of the line between the client and its helper in the person's session.
class PairedLine : public legacy::Stream
{
public:
    // `patience`: seconds without an answer that are too many, 0 = it waits as long as the other side is there.
    PairedLine(int socket, int patience)
        : m_s(socket),
          m_patience(patience)
    {
        const int on = 1;

        setsockopt(m_s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
    }

    ~PairedLine() override { close(m_s); }

    PairedLine(const PairedLine&) = delete;
    PairedLine& operator=(const PairedLine&) = delete;

    std::ptrdiff_t read(char* to, std::size_t max) override
    {
        for (;;)
        {
            const ssize_t n = waits() ? recv(m_s, to, max, 0) : -1;
            if (n >= 0 || errno != EINTR)
            {
                return n;
            }
        }
    }

    bool write(const char* from, std::size_t count) override
    {
        while (count > 0)
        {
            const ssize_t n = send(m_s, from, count, 0);

            if (n < 0 && errno == EINTR)
            {
                continue;
            }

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
    bool waits() const
    {
        if (m_patience == 0)
        {
            return true;
        }

        fd_set set;

        FD_ZERO(&set);
        FD_SET(m_s, &set);

        timeval limit = { m_patience, 0 };

        errno = 0;
        return select(m_s + 1, &set, nullptr, nullptr, &limit) > 0;
    }

    int m_s;
    int m_patience;
};

} // namespace updraft::macosx
