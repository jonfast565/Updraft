// +--------------------------------------------------------------------------------------------------+
// | File:        EventLoop.h                                                                         |
// | Description: A single-threaded run loop on poll(): file-descriptor watchers, one-shot timers and |
// |              a thread-safe post().                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"
#include "updraft/io/Reactor.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace updraft::io
{

// A single-threaded run loop on poll(): file-descriptor watchers, one-shot timers and a thread-safe post().
// Everything but post() and stop() must be called on the loop's thread (or before run()). poll() is enough for
// the connection counts Updraft's servers see, and one code path covers macOS and Linux; the Windows branch
// (WSAPoll, sockets only) is written but not verified.
class UPDRAFT_IO_EXPORT EventLoop : public Reactor
{
public:
    EventLoop();
    ~EventLoop() override;
    EventLoop(const EventLoop&) = delete;
    EventLoop& operator=(const EventLoop&) = delete;

    void run();                      // until stop(); returns at once when stop() came first; may run again
    void stop();                     // any thread: ends the current run, or the next one when none is running
    void post(Callback cb) override; // any thread: runs `cb` on the loop thread, in order

    bool inLoopThread() const { return std::this_thread::get_id() == m_thread.load(); }

    Id after(std::chrono::milliseconds delay, Callback cb) override; // one-shot
    void cancel(Id timer) override;
    Id watch(int fd, int events, FdCallback cb) override;
    void modify(Id watcher, int events) override;
    void unwatch(Id watcher) override;

private:
    struct Watch
    {
        int fd;
        int events;
        FdCallback cb;
    };
    struct Waker;
    using Clock = std::chrono::steady_clock;

    int pollTimeoutMs() const;
    void runPosted();
    void runTimers();
    void dispatch(const std::vector<std::pair<Id, int>>& ready); // each watcher and what it is ready for, 0 = nothing

    std::unique_ptr<Waker> m_waker;
    std::atomic<bool> m_stop{ false };
    std::atomic<std::thread::id> m_thread{};
    std::mutex m_postLock;
    std::vector<Callback> m_posted;
    Id m_next = 1;
    std::map<Id, Watch> m_watches;
    std::multimap<Clock::time_point, Id> m_timerOrder;
    std::map<Id, std::pair<Clock::time_point, Callback>> m_timers;
};

} // namespace updraft::io
