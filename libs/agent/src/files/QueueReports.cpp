#include "QueueReports.h"

#include "updraft/fleet/QueueRecord.h"
#include "updraft/model/SealedLetter.h"

#include <utility>

namespace updraft::agent
{


QueueReports::QueueReports(io::Scheduler& scheduler, Host host)
    : m_host(std::move(host)),
      m_timer(scheduler)
{
    const auto due = [this]
    {
        send();
    };

    m_timer.setCallback(due);
    m_timer.setRepeating(true);
}

// The first change is told at once, and the next ones together.
void QueueReports::changed()
{
    m_news = true;

    if (!m_timer.isActive())
    {
        m_timer.start(kEvery);
        send();
    }
}

void QueueReports::send()
{
    if (!m_news)
    {
        return m_timer.stop();
    }

    if (!m_host.ready())
    {
        return; // the server isn't there: one is enough when it is
    }

    m_news = false;
    m_host.send(fleet::QueueRecord::make(m_host.rows(), m_host.machine, m_host.readers(), m_host.sign,
                                         SealedLetter::random(), base::Time::now()));
}

} // namespace updraft::agent
