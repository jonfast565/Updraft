// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsSockets.h                                                                    |
// | Description: Winsock.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "SocketCalls.h"

#include <string>

namespace updraft::http
{

// Winsock.
class WindowsSockets : public SocketCalls
{
public:
    void prepare(int fd) const override;
    bool wouldBlock() const override;
    std::string lastError() const override;
    bool bindTo(int fd, const addrinfo& where) const override;
    void shutdownWrite(int fd) const override;
    void close(int fd) const override;

    // There SO_REUSEADDR lets another program bind the very same port and take its connections.
    int listenOption() const override { return SO_EXCLUSIVEADDRUSE; }
};

} // namespace updraft::http
