// +--------------------------------------------------------------------------------------------------+
// | File:        Socket.h                                                                            |
// | Description: A connection that lets the other tasks of the desktop go on while it waits.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Stream.h"

#include <functional>
#include <netdb.h>

namespace updraft::riscos
{

// A connection that lets the other tasks of the desktop go on while it waits.
class Socket : public legacy::Stream
{
public:
    // Called many times a second while nothing comes: false gives up.
    using Pause = std::function<bool()>;

    Socket(int patience, Pause pause);
    ~Socket() override;
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    bool connect(const addrinfo& to);
    std::ptrdiff_t read(char* to, std::size_t max) override;
    bool write(const char* from, std::size_t count) override;

    Ready ready() override { return waits(false) != 0 ? Ready::Yes : Ready::No; }

    bool finish() override { return true; }

private:
    bool ready(bool toWrite) const;
    int waits(bool toWrite) const; // 1: it can; 0: not yet; -1: the connection failed

    int m_socket;
    int m_patience; // seconds
    Pause m_pause;
};

} // namespace updraft::riscos
