// +--------------------------------------------------------------------------------------------------+
// | File:        Reactor.h                                                                           |
// | Description: A Scheduler that can also watch file descriptors (sockets): what a curl multi       |
// |              handle needs to run. io::EventLoop is one (poll); io::QtReactor runs on a Qt event  |
// |              loop.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"
#include "updraft/io/Scheduler.h"

#include <functional>

namespace updraft::io
{

// A Scheduler that can also watch file descriptors (sockets): what a curl multi handle needs to run. io::EventLoop
// is one (poll); io::QtReactor runs on a Qt event loop. Everything but post() is called on the reactor's thread.
class UPDRAFT_IO_EXPORT Reactor : public Scheduler
{
public:
    using Id = TimerId;

    enum Events : int
    {
        Read = 1,
        Write = 2
    };

    // `ready` is a mask of Events; a hang-up or error is reported as Read, so the reader sees the end of the stream.
    using FdCallback = std::function<void(int ready)>;

    virtual Id watch(int fd, int events, FdCallback cb) = 0;
    virtual void modify(Id watcher, int events) = 0;
    virtual void unwatch(Id watcher) = 0; // may be called from inside the watcher's own callback
};

} // namespace updraft::io
