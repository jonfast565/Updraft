#include "RequestLink.h"

#include <algorithm>
#include <utility>

namespace updraft::desk_net
{

using live::Parcel;
using live::Transport;
using std::chrono::milliseconds;

RequestLink::RequestLink(io::EventLoop& loop, io::HttpClient& http, Options o, Events e)
    : m_loop(loop),
      m_http(http),
      m_opt(std::move(o)),
      m_events(std::move(e)),
      m_silence(loop),
      m_again(loop),
      m_pumpAgain(loop),
      m_ack(loop)
{
    const auto callback = [this]
    {
        silent();
    };

    m_silence.setCallback(callback);

    const auto onAskAgain = [this]
    {
        ask();
    };

    m_again.setCallback(onAskAgain);

    const auto onPumpAgain = [this]
    {
        pump();
    };

    m_pumpAgain.setCallback(onPumpAgain);

    const auto onAckDue = [this]
    {
        m_ackDue = true;
        pump();
    };

    m_ack.setCallback(onAckDue);
    m_ack.setRepeating(true);
}

RequestLink::~RequestLink()
{
    drop(&m_downCall);
    drop(&m_upCall);
}

// A call may be dropped inside one of its own handlers: it goes afterwards.
void RequestLink::drop(Call* call)
{
    if (const auto before = std::exchange(*call, nullptr))
    {
        before->abort();

        auto path = [before] {};

        m_loop.post(std::move(path));
    }
}

void RequestLink::open(Transport t)
{
    m_transport = t;
    ask();
    m_silence.start(m_opt.greeting);
}

io::HttpRequest RequestLink::request(bool stream, const Parcel& p) const
{
    io::HttpRequest request;
    request.method = "POST";
    request.url = m_opt.url;

    request.setHeader("Content-Type", "application/json");
    request.setHeader("Accept", stream ? "text/event-stream" : "application/json");
    request.setHeader("Authorization", "Bearer " + m_opt.ticket);
    request.setHeader(Parcel::kLink, m_opt.link);
    request.setHeader("User-Agent", "Updraft");
    request.timeoutMs = int(kPatience.count());
    request.body = p.dump();
    return request;
}

void RequestLink::ask()
{
    if (m_over)
    {
        return;
    }

    drop(&m_downCall);

    const bool stream = m_transport == Transport::Events;
    Parcel parcel;
    parcel.ack = m_got;

    m_unsaid = 0;

    const auto answer = m_down = std::make_shared<Answer>(2 * Parcel::kMaxText);
    const std::weak_ptr<Answer> mine = answer;
    io::HttpClient::Handlers handlers;

    handlers.onResponse = [mine](const io::HttpResponse& r)
    {
        if (const auto held = mine.lock())
        {
            held->status = r.status;
        }

        return true;
    };

    handlers.onData = [this, mine, stream](std::string_view chunk)
    {
        const auto held = mine.lock();

        if (!held)
        {
            return false;
        }

        if (!stream || held->status != 200)
        {
            held->body.append(chunk);
            return held->body.size() <= Parcel::kMaxText;
        }

        std::vector<std::string> events;
        const bool ok = held->events.feed(chunk, &events);

        if (m_open)
        {
            m_silence.start(kQuiet); // a beat is a sign of life too
        }

        for (const std::string& e : events)
        {
            if (!mine.expired())
            {
                heard(e);
            }
        }

        return ok;
    };

    handlers.onDone = [this, mine](const base::Error* e)
    {
        const auto held = mine.lock();
        if (held)
        {
            asked(m_downCall && m_downCall->insecure() ? kInsecure
                  : e && held->status == 200           ? 0
                                                       : held->status,
                  held->body);
        }
    };

    m_downCall = m_http.send(request(stream, parcel), std::move(handlers));
}

void RequestLink::asked(int status, const std::string& body)
{
    const bool stream = m_transport == Transport::Events;

    m_down.reset();

    if (!stream && status == 200)
    {
        const std::weak_ptr<int> alive = m_alive;

        heard(body);

        if (!alive.expired() && !m_over && !m_down)
        {
            ask();
        }

        return;
    }

    if (finalStatus(status) || !m_open)
    {
        return over(status);
    }

    m_again.start(pause());
}

void RequestLink::heard(const std::string& text)
{
    auto parcel = Parcel::parse(text);

    if (!parcel || !parcel->carries || parcel->from > m_got)
    {
        return m_open ? m_again.start(pause()) : over(0); // not from the relay, or some are missing
    }

    m_failures = 0;

    const std::weak_ptr<int> alive = m_alive;

    if (!std::exchange(m_open, true))
    {
        m_silence.stop();

        if (m_transport == Transport::Events)
        {
            m_silence.start(kQuiet);
            m_ack.start(kAckEvery); // also how the relay knows that this side is there
        }

        m_events.opened();

        if (alive.expired())
        {
            return;
        }
    }

    const auto had = std::size_t(std::min<std::uint64_t>(m_got - parcel->from, parcel->messages.size()));
    for (std::size_t i = had; i < parcel->messages.size(); ++i)
    {
        ++m_got;
        m_unsaid += parcel->messages[i].size();
        m_events.received(std::move(parcel->messages[i]));

        if (alive.expired() || m_over)
        {
            return;
        }
    }

    if (!parcel->over.empty())
    {
        return over(0);
    }

    if (m_transport == Transport::Events && m_unsaid >= kAckAfter)
    {
        m_ackDue = true;
    }

    pump();
}

// Before the first word: something on the way holds events back until the answer ends. Later: the same has begun.
void RequestLink::silent()
{
    if (!m_open)
    {
        return over(0);
    }

    m_ack.stop();
    m_transport = Transport::Poll;
    ask();
}

void RequestLink::send(std::string message)
{
    m_out.push_back(std::move(message));
    pump();
}

void RequestLink::sayGoodbye()
{
    m_bye = true;

    if (!m_open || m_over)
    {
        return m_events.said();
    }

    m_up.reset(); // the relay may hold it; the goodbye has its messages again
    drop(&m_upCall);
    m_pumpAgain.stop();
    pump();
}

Parcel RequestLink::load() const
{
    Parcel parcel;
    parcel.from = m_sent;
    parcel.ack = m_got;
    parcel.carries = true;

    std::size_t size = 0;
    for (const std::string& m : m_out)
    {
        size += m.size();

        if ((!parcel.messages.empty() && size > Parcel::kBatch) || parcel.messages.size() >= Parcel::kMaxMessages)
        {
            break;
        }

        parcel.messages.push_back(m);
    }

    if (m_bye && parcel.messages.size() == m_out.size())
    {
        parcel.over = "bye";
    }

    return parcel;
}

// One request at a time; what comes meanwhile goes with the next.
void RequestLink::pump()
{
    if (!m_open || m_over || m_up || m_pumpAgain.isActive() || (m_out.empty() && !m_ackDue && !m_bye))
    {
        return;
    }

    m_ackDue = false;
    m_unsaid = 0;
    m_pumpedAt = Clock::now();

    const auto answer = m_up = std::make_shared<Answer>(0);
    const std::weak_ptr<Answer> mine = answer;
    io::HttpClient::Handlers handlers;

    handlers.onResponse = [mine](const io::HttpResponse& r)
    {
        if (const auto held = mine.lock())
        {
            held->status = r.status;
        }

        return true;
    };

    handlers.onData = [mine](std::string_view chunk)
    {
        const auto held = mine.lock();

        if (held)
        {
            held->body.append(chunk);
        }

        return held && held->body.size() <= 64 * 1024;
    };

    handlers.onDone = [this, mine](const base::Error* e)
    {
        const auto held = mine.lock();
        if (held)
        {
            pumped(e && held->status == 200 ? 0 : held->status, held->body);
        }
    };

    const Parcel parcel = load();

    m_carried = !parcel.messages.empty();
    m_upCall = m_http.send(request(false, parcel), std::move(handlers));
}

void RequestLink::pumped(int status, const std::string& body)
{
    m_up.reset();

    const auto p = status == 200 ? Parcel::parse(body) : std::nullopt;

    if (m_bye && (p || finalStatus(status)) && (!p || p->ack >= m_sent + m_out.size()))
    {
        return m_events.said();
    }

    if (finalStatus(status))
    {
        return over(status);
    }

    if (!p || p->ack < m_sent || p->ack > m_sent + m_out.size())
    {
        return m_pumpAgain.start(pause());
    }

    m_failures = 0;

    const bool none = p->ack == m_sent && m_carried; // not what was only queued meanwhile
    std::size_t bytes = 0;

    for (; m_sent < p->ack; ++m_sent)
    {
        bytes += m_out.front().size();
        m_out.pop_front();
    }

    const std::weak_ptr<int> alive = m_alive;

    if (bytes > 0)
    {
        m_events.confirmed(bytes);
    }

    if (alive.expired())
    {
        return;
    }

    // The other side is not there or full: the relay held this for a while. If it did not, this does.
    if (none && Clock::now() - m_pumpedAt < milliseconds(500))
    {
        return m_pumpAgain.start(milliseconds(500));
    }

    pump();
}

// The relay's own no. Anything else may be the network's, and is tried again.
bool RequestLink::finalStatus(int status)
{
    return status == 400 || status == 401 || status == 404 || status == 409;
}

milliseconds RequestLink::pause()
{
    if (m_failures == 0)
    {
        m_failing = Clock::now();
    }

    if (Clock::now() - m_failing > kLost)
    {
        auto path = [this, alive = std::weak_ptr<int>(m_alive)]
        {
            if (!alive.expired())
            {
                over(0);
            }
        };

        m_loop.post(std::move(path));
    }

    return milliseconds(std::min(200 << std::min(m_failures++, 4), 1500));
}

void RequestLink::over(int status)
{
    if (std::exchange(m_over, true))
    {
        return;
    }

    m_down.reset();
    m_up.reset();
    drop(&m_downCall);
    drop(&m_upCall);

    for (io::Timer* t : { &m_silence, &m_again, &m_pumpAgain, &m_ack })
    {
        t->stop();
    }

    if (m_bye)
    {
        return m_events.said();
    }

    m_events.closed(status);
}

} // namespace updraft::desk_net
