// +--------------------------------------------------------------------------------------------------+
// | File:        MutexLatch.h                                                                        |
// | Description: The lock of a session where there are threads.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Latch.h"

#include <mutex>

namespace updraft::files
{

// The lock of a session where there are threads.
class MutexLatch : public Latch
{
public:
    void lock() override { m_lock.lock(); }

    void unlock() override { m_lock.unlock(); }

private:
    std::mutex m_lock;
};

} // namespace updraft::files
