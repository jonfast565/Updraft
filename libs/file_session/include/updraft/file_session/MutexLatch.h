// +--------------------------------------------------------------------------------------------------+
// | File:        MutexLatch.h                                                                        |
// | Description: The lock of a session where there are threads.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Latch.h"

#include <mutex>

namespace updraft::file_session
{

// The lock of a session where there are threads.
class MutexLatch : public files::Latch
{
public:
    void lock() override { m_lock.lock(); }

    void unlock() override { m_lock.unlock(); }

private:
    std::mutex m_lock;
};

} // namespace updraft::file_session
