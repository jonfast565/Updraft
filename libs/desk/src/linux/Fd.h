// +--------------------------------------------------------------------------------------------------+
// | File:        Fd.h                                                                                |
// | Description: A file descriptor that closes itself.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <dbus/dbus.h>
#include <utility>

namespace updraft::desk
{

// A file descriptor that closes itself.
class Fd
{
public:
    Fd() = default;

    explicit Fd(int fd)
        : m_fd(fd)
    {}

    ~Fd() { reset(); }

    Fd(Fd&& o) noexcept
        : m_fd(o.release())
    {}

    Fd& operator=(Fd&& o) noexcept
    {
        if (this != &o)
        {
            reset();
            m_fd = o.release();
        }

        return *this;
    }

    int get() const { return m_fd; }

    int release() { return std::exchange(m_fd, -1); }

    explicit operator bool() const { return m_fd >= 0; }

private:
    void reset();
    int m_fd = -1;
};

} // namespace updraft::desk
