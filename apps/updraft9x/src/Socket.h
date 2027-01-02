// +--------------------------------------------------------------------------------------------------+
// | File:        Socket.h                                                                            |
// | Description: A socket that never blocks for longer than it should.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Library.h"
#include "Winsock.h"

#include <winsock.h> // before windows.h, which would bring Winsock 2
#include <algorithm>
#include <windows.h>

namespace updraft::win9x
{

// A socket that never blocks for longer than it should.
class Socket : public legacy::Stream
{
public:
    Socket(const Library& w, int patience, Winsock::GoOn goOn)
        : m_w(w),
          m_patience(patience),
          m_goOn(std::move(goOn)),
          m_s(w.socket(AF_INET, SOCK_STREAM, 0))
    {}

    ~Socket() override
    {
        if (m_s != INVALID_SOCKET)
        {
            m_w.closesocket(m_s);
        }
    }

    bool connect(unsigned long address, int port, std::string* why);

    std::ptrdiff_t read(char* to, std::size_t max) override
    {
        return ready(false) ? m_w.recv(m_s, to, int(std::min<std::size_t>(max, 16 * 1024)), 0) : -1;
    }

    bool write(const char* from, std::size_t count) override;

    Ready ready() override { return waits(false, 0) != 0 ? Ready::Yes : Ready::No; }

    bool finish() override { return true; }

private:
    bool ready(bool writing) const;
    int waits(bool writing, long microseconds) const; // 1: it can; 0: not yet; -1: the connection failed

    const Library& m_w;
    int m_patience;
    Winsock::GoOn m_goOn;
    SOCKET m_s;
};

} // namespace updraft::win9x
