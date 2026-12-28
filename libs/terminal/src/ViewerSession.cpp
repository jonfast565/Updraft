#include "updraft/terminal/ViewerSession.h"

#include <algorithm>
#include <utility>

namespace updraft::terminal
{

using M = Messages;

ViewerSession::ViewerSession(std::unique_ptr<sealed::Link> link, Options options, Events events)
    : m_opt(std::move(options)),
      m_events(std::move(events)),
      m_line(std::move(link),
             {
                 fleet::SessionProof::Use::Terminal, m_opt.session, m_opt.machineId, m_opt.keys, m_opt.expectedKey,
                 m_opt.quietEnd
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
        ready();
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
        std::optional<int> code;

        {
            const std::lock_guard lock(m_lock);

            code = m_exitCode;
        }

        if (m_events.ended)
        {
            m_events.ended(reason, code);
        }
    };

    return events;
}

void ViewerSession::ready()
{
    M::Ready ready;

    {
        const std::lock_guard lock(m_lock);

        ready = { m_opt.cols, m_opt.rows };
    }

    post(ready);
}

bool ViewerSession::input(std::string_view data)
{
    {
        const std::lock_guard lock(m_lock);

        if (!m_live || m_line.over() || m_pending.size() + data.size() > kMaxPending)
        {
            return false;
        }

        m_pending.append(data);
    }

    pump();
    return true;
}

void ViewerSession::pump()
{
    const std::lock_guard order(m_pumpLock);

    for (;;)
    {
        M::Input next;

        {
            const std::lock_guard lock(m_lock);
            const std::uint64_t room = M::kWindow - (m_sent - m_acked);

            next.data = m_pending.substr(0, std::size_t(std::min<std::uint64_t>(room, M::kChunk)));

            if (next.data.empty())
            {
                return;
            }

            m_pending.erase(0, next.data.size());
            m_sent += next.data.size();
        }

        post(next);
    }
}

void ViewerSession::resize(int cols, int rows)
{
    if (!Wire::validSize(cols, rows))
    {
        return;
    }

    {
        const std::lock_guard lock(m_lock);

        m_opt.cols = cols;
        m_opt.rows = rows;
    }

    if (!m_line.ready())
    {
        return; // Ready will say it
    }

    post(M::Resize
    {
        cols,
        rows
    });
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

void ViewerSession::on(const M::Output& m)
{
    {
        const std::lock_guard lock(m_lock);

        m_received += m.data.size();

        if (!m_live || m_received - m_consumed > M::kWindow)
        {
            return m_line.end("protocol");
        }
    }

    if (m_events.output)
    {
        m_events.output(m.data);
    }
}

void ViewerSession::on(const M::Ack& m)
{
    {
        const std::lock_guard lock(m_lock);

        if (m.total < m_acked || m.total > m_sent)
        {
            return m_line.end("protocol");
        }

        m_acked = m.total;
    }

    pump();
}

void ViewerSession::on(const M::Exit& m)
{
    const std::lock_guard lock(m_lock);

    m_exitCode = m.code;
}

} // namespace updraft::terminal
