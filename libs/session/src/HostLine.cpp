#include "updraft/session/HostLine.h"

#include <utility>

namespace updraft::session
{

using sealed::Handshake;
using sealed::Link;

HostLine::HostLine(Options options, Events events)
    : m_opt(std::move(options)),
      m_events(std::move(events)),
      m_keys(Handshake::KeyPair::make())
{
    m_secure = Handshake::host(
        m_keys, m_opt.viewerKey,
        fleet::SessionProof::text(m_opt.session, m_opt.viewerKey, m_keys.publicKey, m_opt.machineId, m_opt.use));
}

void HostLine::start(Identity identity, std::unique_ptr<Link> link)
{
    m_identity = std::move(identity);
    m_link = std::move(link);
    m_began = Clock::now();
    m_thread = std::thread(
        [this]
        {
            run();
        });
}

void HostLine::close()
{
    {
        const std::lock_guard lock(m_lock);
        m_silent = true;
    }

    end("ended-here");

    if (m_thread.joinable())
    {
        m_thread.join();
    }
}

void HostLine::end(const std::string& reason)
{
    {
        const std::lock_guard lock(m_lock);

        if (!m_reason.empty())
        {
            return;
        }

        m_reason = reason;
    }

    m_events.stopping();
    m_wake.notify_all();
}

bool HostLine::over() const
{
    const std::lock_guard lock(m_lock);
    return !m_reason.empty();
}

void HostLine::begin()
{
    const std::lock_guard lock(m_lock);
    m_begin = true;
    m_wake.notify_all();
}

void HostLine::setLive()
{
    const std::lock_guard lock(m_lock);
    m_live = Clock::now();
}

int HostLine::seconds() const
{
    const std::lock_guard lock(m_lock);
    return m_live == Clock::time_point{}
               ? 0
               : int(std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - m_live).count());
}

void HostLine::run()
{
    if (!m_secure)
    {
        end("protocol");
    }

    Link::Events e;
    e.opened = [this]
    {
        m_link->send(Handshake::encode({ m_keys.publicKey, m_identity.machineKey, m_identity.signature }));
    };

    e.received = [this](const std::string& m)
    {
        received(m);
    };

    e.closed = [this](const std::string&)
    {
        end("disconnected");
    };

    m_link->open(std::move(e));

    while (wait())
    {
        m_events.begin();
    }

    finish();
}

// True when it is to begin.
bool HostLine::wait()
{
    std::unique_lock lock(m_lock);
    for (;;)
    {
        m_wake.wait_for(lock, std::chrono::milliseconds(200),
                        [this]
                        {
                            return !m_reason.empty() || m_begin;
                        });

        if (!m_reason.empty())
        {
            return false;
        }

        if (std::exchange(m_begin, false))
        {
            return true;
        }

        const std::string why = overdue(Clock::now());

        if (why.empty())
        {
            continue;
        }

        lock.unlock();
        end(why);
        return false;
    }
}

std::string HostLine::overdue(Clock::time_point now) const
{
    const Limits& l = m_opt.limits;

    if (m_joined == Clock::time_point{})
    {
        return now - m_began > l.joinWithin ? "no-viewer" : "";
    }

    if (now - m_heard > l.quietEnd)
    {
        return "timeout";
    }

    if (m_live == Clock::time_point{})
    {
        return now - m_joined > l.compareWithin ? "not-compared" : "";
    }

    return now - m_live > l.longest ? "expired" : "";
}

void HostLine::finish()
{
    std::string reason;
    bool joined = false;

    {
        const std::lock_guard lock(m_lock);
        reason = m_reason;
        joined = m_joined != Clock::time_point{};
    }

    const std::string last = m_events.finish(reason);
    if (joined)
    {
        send(last);
    }

    m_link->close();

    {
        const std::lock_guard lock(m_lock);

        if (m_silent)
        {
            return;
        }
    }

    m_events.ended();
}

void HostLine::received(const std::string& message)
{
    std::optional<std::string> plain;

    {
        const std::lock_guard lock(m_sendLock);

        if (m_secure)
        {
            plain = m_secure->channel.open(message);
        }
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

        if (m_joined == Clock::time_point{})
        {
            m_joined = m_heard;
        }
    }

    m_events.received(*plain);
}

void HostLine::send(std::string_view plain)
{
    const std::lock_guard lock(m_sendLock);

    if (m_secure)
    {
        m_link->send(m_secure->channel.seal(plain));
    }
}

} // namespace updraft::session
