#include "updraft/io/QtScheduler.h"

#include <QMetaObject>
#include <QTimerEvent>

#include <algorithm>

namespace updraft::io
{

QtScheduler::~QtScheduler()
{
    for (const auto& [id, p] : m_timers)
    {
        killTimer(p.qtId);
    }
}

void QtScheduler::post(Callback cb)
{
    // queued on this object: dropped with it, run on its thread
    auto runCallback = [cb = std::move(cb)]
    {
        cb();
    };

    QMetaObject::invokeMethod(this, std::move(runCallback), Qt::QueuedConnection);
}

Scheduler::TimerId QtScheduler::after(std::chrono::milliseconds delay, Callback cb)
{
    const int qtId =
        startTimer(std::max<std::chrono::milliseconds>(delay, std::chrono::milliseconds(0)), Qt::PreciseTimer);
    const TimerId id = m_next++;

    m_timers.emplace(id, Pending
    {
        qtId,
        std::move(cb)
    });
    m_byQtId.emplace(qtId, id);
    return id;
}

void QtScheduler::cancel(TimerId timer)
{
    const auto it = m_timers.find(timer);

    if (it == m_timers.end())
    {
        return;
    }

    killTimer(it->second.qtId);
    m_byQtId.erase(it->second.qtId);
    m_timers.erase(it);
}

void QtScheduler::timerEvent(QTimerEvent* e)
{
    const auto found = m_byQtId.find(e->timerId());

    if (found == m_byQtId.end())
    {
        return;
    }

    const TimerId id = found->second;
    Callback cb = std::move(m_timers.at(id).cb);

    cancel(id); // one-shot; the callback may schedule or cancel others
    cb();
}

} // namespace updraft::io
