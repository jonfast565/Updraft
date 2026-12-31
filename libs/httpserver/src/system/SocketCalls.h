// +--------------------------------------------------------------------------------------------------+
// | File:        SocketCalls.h                                                                       |
// | Description: The socket calls that are not the same on Windows and elsewhere: a class for each.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../Socket.h"

#include <string>

namespace updraft::http
{

// The socket calls that are not the same on Windows and elsewhere: a class for each.
class SocketCalls
{
public:
    SocketCalls() = default;
    SocketCalls(const SocketCalls&) = delete;
    SocketCalls& operator=(const SocketCalls&) = delete;
    virtual ~SocketCalls() = default;

    static const SocketCalls& here();

    virtual void prepare(int fd) const = 0; // non-blocking, close-on-exec, no SIGPIPE
    virtual bool wouldBlock() const = 0;
    virtual std::string lastError() const = 0;
    virtual bool bindTo(int fd, const addrinfo& where) const = 0;
    virtual int listenOption() const = 0; // set before binding, so that a restart gets its port again

    virtual int sendFlags() const { return 0; }

    virtual void shutdownWrite(int fd) const = 0;
    virtual void close(int fd) const = 0;
};

} // namespace updraft::http
