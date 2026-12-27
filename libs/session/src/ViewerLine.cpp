#include "updraft/session/ViewerLine.h"

#include <algorithm>
#include <utility>

namespace updraft::session
{

using std::chrono::milliseconds;
using sealed::Handshake;
using sealed::Link;

ViewerLine::ViewerLine(std::unique_ptr<Link> link, Options options, Events events)
    : m_link(std::move(link)),
      m_opt(std::move(options)),
      m_events(std::move(events))
{}

void ViewerLine::start()
{
    m_thread = std::thread(
        [this]
        {
            run();
        });
}

void ViewerLine::close()
{
    {
        const std::lock_guard lock(m_lock);
        m_silent = true;
    }

    end("ended-by-viewer");

    if (m_thread.joinable())
    {
        m_thread.join();
    }
}

void ViewerLine::end(const std::string& reason)
{
    {
        const std::lock_guard lock(m_lock);

        if (m_reason.empty())
        {
            m_reason = reason;
        }
    }

    m_wake.notify_all();
}

bool ViewerLine::over() const
{
    const std::lock_guard lock(m_lock);
    return !m_reason.empty();
}

bool ViewerLine::ready() const
{
    const std::lock_guard lock(m_lock);
    return m_ready;
}

void ViewerLine::run()
{
    Link::Events e;
    e.received = [this](const std::string& m)
    {
        received(m);
    };

    e.closed = [this](const std::string& reason)
    {
        end(reason.empty() ? "disconnected" : reason);
    };

    m_link->open(std::move(e));
    std::unique_lock lock(m_lock);

    while (m_reason.empty())
    {
        m_wake.wait_for(lock, milliseconds(250),
                        [this]
                        {
                            return !m_reason.empty();
                        });
        const auto now = Clock::now();

        if (!m_reason.empty() || !m_answered)
        {
            continue;
        }

        if (now - m_heard > m_opt.quietEnd)
        {
            m_reason = "timeout";
        }

        if (now - m_pinged < milliseconds(1000))
        {
            continue;
        }

        m_pinged = now;
        lock.unlock();
        send(m_events.ping(micros()));
        lock.lock();
    }

    const std::string reason = m_reason;
    lock.unlock();

    if (reason == "ended-by-viewer")
    {
        send(m_events.bye());
    }

    m_link->close();
    lock.lock();
    const bool silent = m_silent;
    lock.unlock();

    if (!silent)
    {
        m_events.ended(reason);
    }
}

void ViewerLine::confirm()
{
    {
        const std::lock_guard lock(m_lock);

        if (!m_answered || m_ready || !m_reason.empty())
        {
            return;
        }

        m_ready = true;
    }

    m_events.ready();
}

void ViewerLine::send(std::string_view plain)
{
    const std::lock_guard lock(m_sendLock);

    if (m_secure)
    {
        m_link->send(m_secure->channel.seal(plain));
    }
}

void ViewerLine::received(const std::string& message)
{
    std::optional<std::string> plain;

    {
        std::unique_lock lock(m_sendLock);
        if (!m_secure)
        {
            lock.unlock();
            return hello(message);
        }

        plain = m_secure->channel.open(message);
    }

    if (!plain)
    {
        return end("tampered");
    }

    {
        const std::lock_guard lock(m_lock);

        if (!m_reason.empty())
        {
            return;
        }

        m_heard = Clock::now();
    }

    m_events.received(*plain);
}

// Nothing the other side says counts until its signature ties this session's keys to the machine's own key.
void ViewerLine::hello(const std::string& message)
{
    using fleet::SessionProof;
    const auto h = Handshake::decode(message);

    if (!h)
    {
        return end("protocol");
    }

    const std::string t =
        SessionProof::text(m_opt.session, m_opt.keys.publicKey, h->hostKey, m_opt.machineId, m_opt.use);

    if (!SessionProof::approvedBy(h->machineKey, h->signature, t))
    {
        return end("not-the-machine");
    }

    const bool known = h->machineKey == m_opt.expectedKey;

    if (!known && !m_opt.expectedKey.empty())
    {
        return end("key-changed");
    }

    auto keys = Handshake::viewer(m_opt.keys, h->hostKey, t);

    if (!keys)
    {
        return end("protocol");
    }

    const std::string code = keys->code;

    {
        const std::lock_guard lock(m_sendLock);
        m_secure = std::move(keys);
    }

    {
        const std::lock_guard lock(m_lock);
        m_answered = true;
        m_heard = Clock::now();
    }

    m_events.answered(h->machineKey, code, known);

    if (known)
    {
        confirm();
    }
}

} // namespace updraft::session
