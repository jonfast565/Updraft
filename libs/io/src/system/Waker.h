// +--------------------------------------------------------------------------------------------------+
// | File:        Waker.h                                                                             |
// | Description: Waits for sockets as poll() does, and wakes that from another thread.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PollFd.h"

#include <cstddef>
#include <memory>

namespace updraft::io
{

// Waits for sockets as poll() does, and wakes that from another thread. What it wakes with is a class for each system.
class Waker
{
public:
    Waker() = default;
    Waker(const Waker&) = delete;
    Waker& operator=(const Waker&) = delete;
    virtual ~Waker() = default;

    static std::unique_ptr<Waker> make();

    virtual int readFd() const = 0; // readable once wake() was called
    virtual void wake() const = 0;
    virtual void drain() const = 0;
    virtual int poll(PollFd* fds, std::size_t n, int timeout) const = 0;
};

} // namespace updraft::io
