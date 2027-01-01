// +--------------------------------------------------------------------------------------------------+
// | File:        DeviceJobs.h                                                                        |
// | Description: Opens and closes devices one after the other, on a thread of its own: a system can  |
// |              take seconds for one.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"

#include <deque>
#include <functional>
#include <mutex>

namespace updraft::desk
{

// Opens and closes devices one after the other, on a thread of its own: a system can take seconds for one.
class DeviceJobs
{
public:
    ~DeviceJobs() { stop(); }

    void add(std::function<void()> job); // starts the thread with the first
    void stop();                         // after the one that runs; those that wait are left out

private:
    void run();

    std::mutex m_lock;
    std::deque<std::function<void()>> m_waiting;
    bool m_over = false;
    base::ThreadHandle m_thread;
};

} // namespace updraft::desk
