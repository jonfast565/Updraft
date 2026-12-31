// +--------------------------------------------------------------------------------------------------+
// | File:        PipeWaker.h                                                                         |
// | Description: macOS, Linux and Haiku: a pipe to itself.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Waker.h"

#include <cstddef>

namespace updraft::io
{

// macOS, Linux and Haiku: a pipe to itself.
class PipeWaker : public Waker
{
public:
    PipeWaker();
    ~PipeWaker() override;

    int readFd() const override { return m_read; }

    void wake() const override;
    void drain() const override;
    int poll(PollFd* fds, std::size_t n, int timeout) const override;

private:
    int m_read = -1;
    int m_write = -1;
};

} // namespace updraft::io
