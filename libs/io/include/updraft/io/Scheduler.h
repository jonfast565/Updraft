// +--------------------------------------------------------------------------------------------------+
// | File:        Scheduler.h                                                                         |
// | Description: Where deferred work runs: io::EventLoop in the Qt-free executables, io::QtScheduler |
// |              under a Qt event loop.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"

#include <chrono>
#include <cstdint>
#include <functional>

namespace updraft::io
{

// Where deferred work runs: io::EventLoop in the Qt-free executables, io::QtScheduler under a Qt event loop. Code
// written against this runs in either, so a component can move off Qt before its executable does.
// Callbacks run on the scheduler's thread; post() may be called from any thread, the rest only from that thread.
class UPDRAFT_IO_EXPORT Scheduler
{
public:
    using Callback = std::function<void()>;
    using TimerId = std::uint64_t; // never 0

    virtual ~Scheduler() = default;
    virtual void post(Callback cb) = 0;                                      // runs soon, in order
    virtual TimerId after(std::chrono::milliseconds delay, Callback cb) = 0; // one-shot
    virtual void cancel(TimerId timer) = 0; // a timer that has fired or was cancelled is ignored
};

} // namespace updraft::io
