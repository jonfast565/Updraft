#include "updraft/file_session/HostSession.h"

#include "updraft/files/Wire.h"

#include <chrono>

namespace updraft::file_session
{

using files::Exchange;
using files::HostTalk;
using files::Wire;
using M = files::Messages;
using namespace std::chrono_literals;

// The courier with its lock. A worker may still hold it when the session is gone: it sends nothing then.
struct HostSession::Carrier
{
    explicit Carrier(Exchange::Events events)
        : exchange(latch, std::move(events))
    {}

    files::MutexLatch latch;
    Exchange exchange;
};

HostSession::HostSession(Options options, Events events)
    : m_opt(std::move(options)),
      m_events(std::move(events)),
      m_line({ fleet::SessionProof::Use::Files, m_opt.session, m_opt.viewerKey, m_opt.machineId, m_opt.limits },
             this->events())
{
    Exchange::Events out;

    out.send = [this](const std::string& plain)
    {
        m_line.send(plain);
    };

    out.wake = [this, wake = m_events.wake]
    {
        m_answers.wakeUp();
        wake();
    };

    m_carrier = std::make_shared<Carrier>(std::move(out));
    m_courier = std::shared_ptr<files::Courier>(m_carrier, &m_carrier->exchange);

    m_opt.talk.stopping = [this]() -> bool
    {
        return m_answers.stopping();
    };

    m_talk = std::make_unique<HostTalk>(m_carrier->latch, *m_opt.disk, *m_opt.reach, *m_opt.desk, m_carrier->exchange,
                                        m_opt.talk);
}

HostSession::~HostSession()
{
    m_line.close();
    m_carrier->exchange.close();
}

session::HostLine::Events HostSession::events()
{
    session::HostLine::Events events;

    events.received = [this](const std::string& plain)
    {
        received(plain);
    };

    events.begin = [this]
    {
        begin();
    };

    events.stopping = [this]
    {
        m_answers.askToStop();
    };

    events.finish = [this](const std::string& reason)
    {
        return finish(reason);
    };

    events.ended = [this]
    {
        m_events.ended(m_summary);
    };

    return events;
}

void HostSession::received(const std::string& plain)
{
    const auto message = Wire::decode(plain);

    if (!message)
    {
        return m_line.end("protocol");
    }

    if (const auto* ping = std::get_if<M::Ping>(&*message))
    {
        return m_line.send(Wire::encode(M::Pong
        {
            ping->stamp
        }));
    }

    if (std::holds_alternative<M::Bye>(*message))
    {
        return m_line.end("ended-by-viewer");
    }

    if (std::holds_alternative<M::Ready>(*message) && !m_ready.exchange(true))
    {
        return m_line.begin();
    }

    if (!m_live || !m_talk->received(*message, plain.size()))
    {
        return m_line.end("protocol");
    }

    m_answers.wakeUp();
}

void HostSession::begin()
{
    m_line.setLive();
    m_summary.started = true;
    m_live = true;
    m_events.live(m_courier); // whoever lets the queue work knows the courier before anybody wants to travel
    m_talk->welcome();

    const auto identity = [this]
    {
        talk();
    };

    m_answers.start(identity);
}

void HostSession::talk()
{
    while (!m_answers.stopping())
    {
        // an answer may take long, and meanwhile the queue is told of, too
        for (auto told = std::chrono::steady_clock::now(); !m_answers.stopping() && m_talk->answer();)
        {
            if (std::chrono::steady_clock::now() - told > 250ms)
            {
                m_talk->tell();
                told = std::chrono::steady_clock::now();
            }
        }

        m_talk->tell();
        m_answers.waitForWake(250ms);
    }
}

std::string HostSession::finish(const std::string& reason)
{
    m_carrier->exchange.close();
    m_answers.stop();
    m_summary.reason = reason;
    m_summary.acts = m_talk->acts();

    if (m_summary.started)
    {
        m_summary.seconds = m_line.seconds();
    }

    return Wire::encode(M::Bye
    {
        reason
    });
}

} // namespace updraft::file_session
