#include "updraft/manage/ViewerSession.h"

#include "updraft/manage/Limits.h"

#include <algorithm>
#include <utility>

namespace updraft::manage
{

using M = Messages;

ViewerSession::ViewerSession(std::unique_ptr<sealed::Link> link, Options options, Events events)
    : m_events(std::move(events)),
      m_line(std::move(link),
             {
                 fleet::SessionProof::Use::Manage, options.session, options.machineId, options.keys,
                 options.expectedKey, options.quietEnd
             },
             this->events())
{}

ViewerSession::~ViewerSession()
{
    m_line.close();
}

session::ViewerLine::Events ViewerSession::events()
{
    session::ViewerLine::Events events;

    events.answered = [this](const std::string& key, const std::string& code, bool known)
    {
        if (m_events.answered)
        {
            m_events.answered(key, code, known);
        }
    };

    events.ready = [this]
    {
        post(M::Ready{});
    };

    events.received = [this](const std::string& plain)
    {
        received(plain);
    };

    events.ping = [](std::uint64_t stamp)
    {
        return Wire::encode(M::Ping
        {
            stamp
        });
    };

    events.bye = []
    {
        return Wire::encode(M::Bye
        {
            "ended-by-viewer"
        });
    };

    events.ended = [this](const std::string& reason)
    {
        if (m_events.ended)
        {
            m_events.ended(reason);
        }
    };

    return events;
}

template <class Q>
std::uint32_t ViewerSession::ask(Q q)
{
    {
        const std::lock_guard lock(m_lock);

        if (!m_live)
        {
            return 0;
        }

        q.id = ++m_last;
    }

    post(q);
    return q.id;
}

std::uint32_t ViewerSession::act(ServiceOp op, const std::string& name)
{
    return ask(M::Act
    {
        0,
        op,
        name
    });
}

std::uint32_t ViewerSession::endProcess(std::uint64_t pid, std::uint64_t started, bool force)
{
    return ask(M::End
    {
        0,
        pid,
        started,
        force
    });
}

std::uint32_t ViewerSession::readLog(const LogFilter& filter)
{
    return ask(M::ReadLog
    {
        0,
        filter
    });
}

std::uint32_t ViewerSession::list(M::What what)
{
    M::List list
    {
        0,
        what
    };

    {
        const std::lock_guard lock(m_lock);

        if (!m_live)
        {
            return 0;
        }

        list.id = ++m_last;
        m_open[list.id].what = what;
    }

    post(list);
    return list.id;
}

void ViewerSession::stopLog()
{
    tell(M::StopLog{});
}

void ViewerSession::finishLog(std::uint32_t id)
{
    tell(M::FinishLog
    {
        id
    });
}

void ViewerSession::tell(const Wire::Any& m)
{
    {
        const std::lock_guard lock(m_lock);

        if (!m_live)
        {
            return;
        }
    }

    post(m);
}

void ViewerSession::consumed(std::size_t bytes)
{
    const std::lock_guard inOrder(m_ackLock); // a total that goes back ends the session at the other side
    M::Ack ack;

    {
        const std::lock_guard lock(m_lock);

        m_consumed = std::min(m_consumed + bytes, m_received);
        ack.total = m_consumed;
    }

    post(ack);
}

void ViewerSession::received(const std::string& plain)
{
    const auto wire = Wire::decode(plain);

    if (!wire)
    {
        return m_line.end("protocol");
    }

    m_size = plain.size();

    {
        const std::lock_guard lock(m_lock);

        const bool early = std::holds_alternative<M::Welcome>(*wire) || std::holds_alternative<M::Pong>(*wire) ||
                           std::holds_alternative<M::Bye>(*wire);
        if (!m_live && !early)
        {
            return m_line.end("protocol");
        }
    }

    const auto handleMessage = [this](const auto& x)
    {
        on(x);
    };

    std::visit(handleMessage, *wire);
}

void ViewerSession::on(const M::Welcome& m)
{
    bool was = false;

    {
        const std::lock_guard lock(m_lock);

        was = std::exchange(m_live, true);
    }

    if (was || !m_line.ready())
    {
        return m_line.end("protocol");
    }

    if (m_events.welcome)
    {
        m_events.welcome(m);
    }
}

template <class T>
void ViewerSession::add(std::uint32_t id, M::What what, std::vector<T> Answer::* to, const std::vector<T>& items,
                        std::size_t most)
{
    const std::lock_guard lock(m_lock);
    const auto it = m_open.find(id);

    if (it == m_open.end() || it->second.what != what || (it->second.*to).size() + items.size() > most)
    {
        return m_line.end("protocol");
    }

    (it->second.*to).insert((it->second.*to).end(), items.begin(), items.end());
}

void ViewerSession::on(const M::Services& m)
{
    add(m.id, M::What::Services, &Answer::services, m.items, Limits::kServices);
}

void ViewerSession::on(const M::Sources& m)
{
    add(m.id, M::What::Sources, &Answer::sources, m.items, Limits::kSources);
}

void ViewerSession::on(const M::Processes& m)
{
    const std::lock_guard lock(m_lock);
    const auto it = m_open.find(m.id);

    if (it == m_open.end() || it->second.what != M::What::Processes ||
        it->second.processes.items.size() + m.items.size() > Limits::kProcesses)
    {
        return m_line.end("protocol");
    }

    Processes& processes = it->second.processes;
    processes.ms = m.ms;
    processes.cores = m.cores;

    processes.items.insert(processes.items.end(), m.items.begin(), m.items.end());
}

void ViewerSession::on(const M::Lines& m)
{
    {
        const std::lock_guard lock(m_lock);

        m_received += m_size;

        if (m_received - m_consumed > M::kWindow + 8 * M::kPart)
        {
            return m_line.end("protocol");
        }
    }

    if (m_events.lines)
    {
        m_events.lines(m, m_size);
    }
}

void ViewerSession::on(const M::Done& m)
{
    std::optional<Answer> answer;

    {
        const std::lock_guard lock(m_lock);

        if (const auto it = m_open.find(m.id); it != m_open.end())
        {
            answer = std::move(it->second);
            m_open.erase(it);
        }
    }

    if (!answer)
    {
        if (m_events.done)
        {
            m_events.done(m.id, m.code);
        }

        return;
    }

    if (answer->what == M::What::Services && m_events.services)
    {
        m_events.services(std::move(answer->services), m.code);
    }

    if (answer->what == M::What::Processes && m_events.processes)
    {
        m_events.processes(std::move(answer->processes), m.code);
    }

    if (answer->what == M::What::Sources && m_events.sources)
    {
        m_events.sources(std::move(answer->sources), m.code);
    }
}

} // namespace updraft::manage
