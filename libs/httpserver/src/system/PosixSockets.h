// +--------------------------------------------------------------------------------------------------+
// | File:        PosixSockets.h                                                                      |
// | Description: macOS, Linux and Haiku.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "SocketCalls.h"

#include <string>

namespace updraft::http
{

// macOS, Linux and Haiku.
class PosixSockets : public SocketCalls
{
public:
    void prepare(int fd) const override;
    bool wouldBlock() const override;
    std::string lastError() const override;
    bool bindTo(int fd, const addrinfo& where) const override;
    void shutdownWrite(int fd) const override;
    void close(int fd) const override;

    int listenOption() const override { return SO_REUSEADDR; } // only skips the wait after a restart

    int sendFlags() const override;
};

} // namespace updraft::http
