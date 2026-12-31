// +--------------------------------------------------------------------------------------------------+
// | File:        ThreadHandle.h                                                                      |
// | Description: Holds a thread, so that whoever has the handle can manage it: start it, ask it to   |
// |              stop, wait for it.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>

namespace updraft::base
{

// Holds a thread, so that whoever has the handle can manage it: start it, ask it to stop, wait for it. The work itself
// can be another object's, which gets the handle as const and asks it whether it has to stop.
class UPDRAFT_BASE_EXPORT ThreadHandle
{
public:
    ThreadHandle() = default;

    ~ThreadHandle() { stop(); }

    ThreadHandle(const ThreadHandle&) = delete;
    ThreadHandle& operator=(const ThreadHandle&) = delete;

    // Waits for the one before first, without asking it to stop.
    template <typename Work>
    void start(Work work)
    {
        wait();
        m_stop = false;

        auto run = [this, work = std::move(work)]() mutable
        {
            m_id = std::this_thread::get_id();
            work();
        };

        m_thread = std::thread(std::move(run));
    }

    void askToStop(); // returns at once, and wakes sleepFor()
    void wait();      // until the work is done; does nothing when the thread itself calls it
    void stop();      // asks, then waits

    void wakeUp(); // ends waitForWake(), or the next one if it isn't waiting now

    void letGo(); // called by the thread itself: it goes on without the handle, and must not use it any more

    bool started() const { return m_thread.joinable(); } // and nobody has waited for it yet

    bool isCurrent() const { return m_id == std::this_thread::get_id(); }

    // For the work. The flag can be given to what takes one to look at.
    const std::atomic<bool>& stopping() const { return m_stop; }

    bool sleepFor(std::chrono::milliseconds time) const; // false: it has to stop
    bool waitForWake(std::chrono::milliseconds longest); // likewise

private:
    std::thread m_thread;
    std::atomic<std::thread::id> m_id{}; // set by the thread, which may ask before start() returned
    std::atomic<bool> m_stop{ false };
    bool m_woken = false; // with m_lock
    mutable std::mutex m_lock;
    mutable std::condition_variable m_wake;
};

} // namespace updraft::base
