// +--------------------------------------------------------------------------------------------------+
// | File:        Latch.h                                                                             |
// | Description: A lock where there are threads, and nothing where there are none: the systems of    |
// |              the old clients know no locks.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::files
{

// A lock where there are threads, and nothing where there are none: the systems of the old clients know no locks.
class Latch
{
public:
    // Holds it until it goes away.
    class Hold
    {
    public:
        explicit Hold(Latch& latch)
            : m_latch(latch)
        {
            m_latch.lock();
        }

        ~Hold() { m_latch.unlock(); }

        Hold(const Hold&) = delete;
        Hold& operator=(const Hold&) = delete;

    private:
        Latch& m_latch;
    };

    virtual ~Latch() = default;

    virtual void lock() {}

    virtual void unlock() {}
};

} // namespace updraft::files
