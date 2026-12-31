// +--------------------------------------------------------------------------------------------------+
// | File:        SocketWaker.h                                                                       |
// | Description: Windows: a UDP socket on the loopback address, connected to itself.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Waker.h"

#include <cstddef>

namespace updraft::io
{

// Windows: a UDP socket on the loopback address, connected to itself.
class SocketWaker : public Waker
{
public:
    SocketWaker();
    ~SocketWaker() override;

    int readFd() const override { return m_read; }

    void wake() const override;
    void drain() const override;
    int poll(PollFd* fds, std::size_t n, int timeout) const override;

private:
    int m_read = -1;
    int m_write = -1;
};

} // namespace updraft::io
