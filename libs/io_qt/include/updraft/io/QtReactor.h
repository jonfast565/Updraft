// +--------------------------------------------------------------------------------------------------+
// | File:        QtReactor.h                                                                         |
// | Description: io::Reactor on the Qt event loop of the thread that creates it: timers and posts    |
// |              through QtScheduler, descriptors through QSocketNotifier.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/QtScheduler.h"
#include "updraft/io/Reactor.h"
#include "updraft/io_qt/Export.h"

#include <map>
#include <memory>

class QSocketNotifier;

namespace updraft::io
{

// io::Reactor on the Qt event loop of the thread that creates it: timers and posts through QtScheduler, descriptors
// through QSocketNotifier. It lets std code that needs a reactor (the curl client) run under a Qt application.
class UPDRAFT_IO_QT_EXPORT QtReactor : public Reactor
{
public:
    QtReactor();
    ~QtReactor() override;
    QtReactor(const QtReactor&) = delete;
    QtReactor& operator=(const QtReactor&) = delete;

    void post(Callback cb) override { m_scheduler.post(std::move(cb)); }

    TimerId after(std::chrono::milliseconds delay, Callback cb) override
    {
        return m_scheduler.after(delay, std::move(cb));
    }

    void cancel(TimerId timer) override { m_scheduler.cancel(timer); }

    Id watch(int fd, int events, FdCallback cb) override;
    void modify(Id watcher, int events) override;
    void unwatch(Id watcher) override;

private:
    struct Watch;
    QtScheduler m_scheduler;
    Id m_next = 1;
    std::map<Id, std::unique_ptr<Watch>> m_watches;
};

} // namespace updraft::io
