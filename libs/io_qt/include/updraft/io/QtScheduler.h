// +--------------------------------------------------------------------------------------------------+
// | File:        QtScheduler.h                                                                       |
// | Description: io::Scheduler on the Qt event loop of the thread that creates it.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Scheduler.h"
#include "updraft/io_qt/Export.h"

#include <QObject>

#include <map>

namespace updraft::io
{

// io::Scheduler on the Qt event loop of the thread that creates it. Timers are QObject timers (precise); destroying
// the scheduler drops every pending timer and post.
class UPDRAFT_IO_QT_EXPORT QtScheduler : public QObject, public Scheduler
{
public:
    QtScheduler() = default;
    ~QtScheduler() override;
    void post(Callback cb) override;
    TimerId after(std::chrono::milliseconds delay, Callback cb) override;
    void cancel(TimerId timer) override;

protected:
    void timerEvent(QTimerEvent* e) override;

private:
    struct Pending
    {
        int qtId;
        Callback cb;
    };

    TimerId m_next = 1;
    std::map<TimerId, Pending> m_timers;
    std::map<int, TimerId> m_byQtId;
};

} // namespace updraft::io
