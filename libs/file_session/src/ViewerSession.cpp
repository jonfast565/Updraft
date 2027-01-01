#include "updraft/file_session/ViewerSession.h"

#include <utility>

namespace updraft::file_session
{

using files::Exchange;
using files::Wire;
using M = files::Messages;

struct ViewerSession::Carrier
{
    explicit Carrier(Exchange::Events events)
        : exchange(latch, std::move(events))
    {}

    MutexLatch latch;
    Exchange exchange;
};

ViewerSession::ViewerSession(std::unique_ptr<sealed::Link> link, Options options, Transfers& transfers, Events events)
    : m_transfers(transfers),
      m_events(std::move(events)),
      m_line(std::move(link),
             {
                 fleet::SessionProof::Use::Files, options.session, options.machineId, options.keys, options.expectedKey,
                 options.quietEnd
             },
             this->events())
{
    Exchange::Events out;

    out.send = [this](const std::string& plain)
    {
        m_line.send(plain);
    };

    out.wake = [transfers = &m_transfers]
    {
        transfers->wake();
    };

    m_carrier = std::make_shared<Carrier>(std::move(out));
}

ViewerSession::~ViewerSession()
{
    m_line.close();
    leave();
}

void ViewerSession::leave()
{
    m_carrier->exchange.close();
    m_transfers.join(nullptr);
}

session::ViewerLine::Events ViewerSession::events()
{
    session::ViewerLine::Events events;

    events.answered = [this](const std::string& key, const std::string& code, bool known)
    {
        m_events.answered(key, code, known);
    };

    events.ready = [this]
    {
        m_line.send(Wire::encode(M::Ready{}));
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
        leave();
        m_events.ended(reason);
    };

    return events;
}

std::uint32_t ViewerSession::number()
{
    return m_live ? ++m_last : 0;
}

std::uint32_t ViewerSession::list(const std::string& folder)
{
    std::uint32_t id = 0;

    {
        const std::lock_guard lock(m_lock);

        id = number();

        if (id)
        {
            m_lists[id];
        }
    }

    if (id)
    {
        m_carrier->exchange.say(M::List
        {
            id,
            folder
        });
    }

    return id;
}

std::uint32_t ViewerSession::measure(const std::vector<std::string>& paths)
{
    std::uint32_t id = 0;

    {
        const std::lock_guard lock(m_lock);

        id = number();

        if (id)
        {
            m_measures[id].id = id;
        }
    }

    if (id)
    {
        m_carrier->exchange.say(M::Measure
        {
            id,
            paths
        });
    }

    return id;
}

std::uint32_t ViewerSession::add(const files::Operation& op, const std::vector<std::string>& mine)
{
    std::uint32_t id = 0;

    {
        const std::lock_guard lock(m_lock);

        id = number();

        if (id)
        {
            m_adds[id] = { op, mine };
        }
    }

    if (id)
    {
        m_carrier->exchange.say(M::Add
        {
            id,
            op
        });
    }

    return id;
}

std::uint32_t ViewerSession::alter(std::uint64_t operation, M::Change change)
{
    std::uint32_t id = 0;

    {
        const std::lock_guard lock(m_lock);

        id = number();
    }

    if (id)
    {
        m_carrier->exchange.say(M::Alter
        {
            id,
            operation,
            change
        });
    }

    return id;
}

void ViewerSession::received(const std::string& plain)
{
    const auto message = Wire::decode(plain);

    if (!message)
    {
        return m_line.end("protocol");
    }

    if (const auto* pong = std::get_if<M::Pong>(&*message))
    {
        return m_line.pong(pong->stamp);
    }

    if (const auto* bye = std::get_if<M::Bye>(&*message))
    {
        return m_line.end(bye->reason.empty() ? "ended" : bye->reason);
    }

    if (const auto* welcome = std::get_if<M::Welcome>(&*message))
    {
        return on(*welcome);
    }

    {
        const std::lock_guard lock(m_lock);

        if (!m_live)
        {
            return m_line.end("protocol");
        }
    }

    if (const auto good = m_carrier->exchange.received(*message, plain.size()))
    {
        return *good ? void() : m_line.end("protocol");
    }

    if (const auto* entries = std::get_if<M::Entries>(&*message))
    {
        on(*entries, plain.size());
    }
    else if (const auto* measured = std::get_if<M::Measured>(&*message))
    {
        on(*measured);
    }
    else if (const auto* done = std::get_if<M::Done>(&*message))
    {
        on(*done);
    }
    else if (const auto* rows = std::get_if<M::Rows>(&*message))
    {
        on(*rows);
    }
    else
    {
        m_line.end("protocol"); // only a console asks that
    }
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

    m_transfers.join(std::shared_ptr<files::Courier>(m_carrier, &m_carrier->exchange));
    m_events.welcome(m);
}

void ViewerSession::on(const M::Entries& m, std::size_t size)
{
    bool good = false;

    {
        const std::lock_guard lock(m_lock);
        const auto it = m_lists.find(m.id);

        good = it != m_lists.end() && it->second.size() + m.items.size() <= M::kEntries;

        if (good)
        {
            it->second.insert(it->second.end(), m.items.begin(), m.items.end());
        }
    }

    if (!good)
    {
        return m_line.end("protocol");
    }

    m_carrier->exchange.tookCounted(size);
}

void ViewerSession::on(const M::Measured& m)
{
    const std::lock_guard lock(m_lock);

    if (const auto it = m_measures.find(m.id); it != m_measures.end())
    {
        it->second = m;
    }
}

void ViewerSession::on(const M::Done& m)
{
    std::unique_lock lock(m_lock);

    if (auto list = m_lists.extract(m.id))
    {
        lock.unlock();
        return m_events.entries(m.id, std::move(list.mapped()), m.code);
    }

    if (auto measure = m_measures.extract(m.id))
    {
        lock.unlock();
        return m_events.measured(measure.mapped(), m.code);
    }

    const auto add = m_adds.extract(m.id);

    lock.unlock();

    if (add && m.code.empty() && add.mapped().op.travels())
    {
        m_transfers.begin(m.number, add.mapped().op, add.mapped().mine);
    }

    m_events.done(m.id, m.code);
}

void ViewerSession::settle(const std::vector<files::Listed>& rows, bool all)
{
    {
        const std::lock_guard lock(m_lock);

        if (!m_adds.empty())
        {
            return; // one of them may be what is told of: the next time
        }
    }

    const Transfers::Unsettled unsettled = m_transfers.told(rows, all);

    for (const std::uint64_t op : unsettled.unknown)
    {
        m_carrier->exchange.say(M::Stop
        {
            op
        });
    }

    for (const auto& [op, code] : unsettled.over)
    {
        m_carrier->exchange.say(M::Took
        {
            op,
            code
        });
    }

    for (const std::uint64_t op : unsettled.waiting)
    {
        alter(op, M::Change::Resume);
    }
}

void ViewerSession::on(const M::Rows& m)
{
    m_rows.insert(m_rows.end(), m.items.begin(), m.items.end());

    if (m_rows.size() > files::FileBook::kMost)
    {
        return m_line.end("protocol");
    }

    if (m.last)
    {
        const auto rows = std::exchange(m_rows, {});

        settle(rows, m.all);
        m_events.rows(rows, m.all);
    }
}

} // namespace updraft::file_session
