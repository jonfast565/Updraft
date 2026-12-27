#include "updraft/desk_net/RelayLink.h"

#include "RequestLink.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Url.h"
#include "updraft/io/SystemProxy.h"
#include "updraft/ws_client/Client.h"

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <thread>
#include <utility>

namespace updraft::desk_net
{

using live::Transport;

namespace
{

// Which transport last worked for a relay. A network that lets no WebSocket through does not change in between two
// sessions, and finding out takes a while each time.
class Remembered
{
public:
    static std::optional<Transport> of(const std::string& relay)
    {
        const std::lock_guard l(s_lock);
        const auto it = s_known.find(relay);

        if (it == s_known.end() || std::chrono::steady_clock::now() - it->second.second > std::chrono::minutes(30))
        {
            return std::nullopt;
        }

        return it->second.first;
    }

    static void set(const std::string& relay, Transport t)
    {
        const std::lock_guard l(s_lock);

        if (t == Transport::WebSocket)
        {
            s_known.erase(relay);
        }
        else
        {
            s_known.try_emplace(relay, t,
                                std::chrono::steady_clock::now()); // not renewed: a better one gets its chance again
        }
    }

    static void forget(const std::string& relay)
    {
        const std::lock_guard l(s_lock);
        s_known.erase(relay);
    }

private:
    static inline std::mutex s_lock;
    static inline std::map<std::string, std::pair<Transport, std::chrono::steady_clock::time_point>> s_known;
};

} // namespace

// The WebSocket has a thread of its own and its messages go straight through; everything else happens on this one's loop.
class RelayLink::Impl
{
public:
    explicit Impl(Options o)
        : m_opt(std::move(o)),
          m_http(m_loop),
          m_greeting(m_loop),
          m_limit(m_loop)
    {
        m_link = base::Crypto::toHex(base::Crypto::randomBytes(16));

        if (m_opt.transports.empty())
        {
            m_opt.transports = live::Transports::all();
        }

        m_tls = m_opt.url.starts_with("wss:");

        const auto u = base::Url::parse(m_opt.url);
        if (!u || !(m_tls || u->scheme() == "ws"))
        {
            return; // the grant's relay is one of these; anything else is nowhere to go
        }

        m_rest = m_opt.url.substr(m_opt.url.find(':'));

        if (m_rest.ends_with('/'))
        {
            m_rest.pop_back();
        }

        m_rest += "/v1/desk/" + m_opt.session + (m_opt.role == Role::Agent ? "/agent" : "/viewer");

        if (!m_opt.caFile.empty())
        {
            m_http.setCaFile(m_opt.caFile);
        }

        if (m_opt.proxy)
        {
            m_http.setProxy(*m_opt.proxy);
        }
        else
        {
            m_http.setProxyResolver(&io::SystemProxy::forUrl);
        }

        m_greeting.setCallback(
            [this]
            {
                failed("unreachable", 0);
            });
        m_limit.setCallback(
            [this]
            {
                m_loop.stop();
            });
    }

    ~Impl()
    {
        close();

        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    void open(Events e)
    {
        m_events = std::move(e);
        m_loop.post(
            [this]
            {
                start();
            });
        m_thread = std::thread(
            [this]
            {
                m_loop.run();
                m_requests.reset();
            });
    }

    void send(std::string message)
    {
        const std::lock_guard l(m_lock);

        if (m_live == Transport::WebSocket)
        {
            return m_socket->send(std::move(message));
        }

        m_queued += message.size();
        m_waiting.push_back(std::move(message));
        m_loop.post(
            [this]
            {
                hand();
            });
    }

    std::size_t queued() const
    {
        const std::lock_guard l(m_lock);
        return m_queued + (m_live == Transport::WebSocket ? m_socket->queued() : 0);
    }

    std::optional<Transport> transport() const
    {
        const std::lock_guard l(m_lock);
        return m_live;
    }

    void close();

private:
    void start();
    void openSocket();
    void openRequests(Transport t);
    bool greeted(Transport t);
    void failed(const std::string& why, int status);
    void ended(const std::string& why);
    void hand();

    Options m_opt;
    std::string m_link, m_rest; // m_rest: the address after its scheme; empty: none
    bool m_tls = false;
    Events m_events;
    io::EventLoop m_loop;
    io::CurlHttpClient m_http;
    io::Timer m_greeting, m_limit;
    std::unique_ptr<RequestLink> m_requests;
    std::size_t m_step = 0, m_tried = 0;
    std::string m_why;         // the first failure; a refusal is worth more
    mutable std::mutex m_lock; // m_socket, m_live, m_waiting and m_queued
    std::unique_ptr<ws::Client> m_socket;
    std::optional<Transport> m_live;
    std::vector<std::string> m_waiting; // sent before there was a connection, or not yet seen by the loop
    std::size_t m_queued = 0;
    std::atomic<bool> m_silent{ false }, m_over{ false };
    std::thread m_thread;
};

void RelayLink::Impl::start()
{
    if (m_silent)
    {
        return;
    }

    if (m_rest.empty())
    {
        return ended("unreachable");
    }

    if (const auto known = Remembered::of(m_opt.url))
    {
        const auto it = std::find(m_opt.transports.begin(), m_opt.transports.end(), *known);
        if (it != m_opt.transports.end())
        {
            m_step = std::size_t(it - m_opt.transports.begin());
        }
    }

    const Transport t = m_opt.transports[m_step];
    if (t == Transport::WebSocket)
    {
        openSocket();
    }
    else
    {
        openRequests(t);
    }
}

void RelayLink::Impl::openSocket()
{
    ws::Client::Options c;
    c.url = (m_tls ? "wss" : "ws") + m_rest;
    c.bearer = m_opt.ticket;
    c.caFile = m_opt.caFile;
    c.binary = true;

    c.headers =
    {
        {
            live::Parcel::kLink,
            m_link
        }
    };

    m_greeting.start(m_opt.greeting);
    auto socket = std::make_unique<ws::Client>(std::move(c));
    ws::Client* s = socket.get();

    {
        const std::lock_guard l(m_lock);
        m_socket = std::move(socket);
    }

    ws::Client::Events e;
    // A relay from before there was a choice says no first word: there, being accepted has to do.
    e.opened = [this, s]
    {
        if (s->answered(live::Parcel::kLink).empty())
        {
            greeted(Transport::WebSocket);
        }
    };

    e.received = [this, s](std::string m)
    {
        if (transport())
        {
            return m_events.received(std::move(m));
        }

        s->send({}); // the first word, and the answer that says it came through
        greeted(Transport::WebSocket);
    };

    e.closed = [this, s, turn = m_tried](const std::string& why)
    {
        m_loop.post(
            [this, turn, why, status = s->status()]
            {
                if (turn != m_tried)
                {
                    return;
                }

                transport() ? ended("disconnected") : failed(why, status == 101 ? 0 : status);
            });
    };

    s->open(std::move(e));
}

void RelayLink::Impl::openRequests(Transport t)
{
    m_greeting.stop();
    RequestLink::Events e;
    e.opened = [this, t]
    {
        greeted(t);
    };

    e.received = [this](std::string m)
    {
        if (!m_silent)
        {
            m_events.received(std::move(m));
        }
    };

    e.closed = [this, turn = m_tried](int status)
    {
        m_loop.post(
            [this, turn, status]
            {
                if (turn != m_tried)
                {
                    return;
                }

                transport() ? ended("disconnected")
                            : failed(status == RequestLink::kInsecure ? "tls"
                                     : status == 409                  ? "taken"
                                     : status >= 400                  ? "refused"
                                                                      : "unreachable",
                                     status);
            });
    };

    e.confirmed = [this](std::size_t bytes)
    {
        const std::lock_guard l(m_lock);
        m_queued -= bytes;
    };

    e.said = [this]
    {
        m_loop.stop();
    };

    m_requests = std::make_unique<RequestLink>(
        m_loop, m_http,
        RequestLink::Options
        {
            (m_tls ? "https" : "http") + m_rest,
            m_opt.ticket,
            m_link,
            m_opt.greeting
        },
        std::move(e));
    m_requests->open(t);
}

// On the WebSocket's thread or the loop's. What was sent meanwhile goes out before anything that is sent from now on.
bool RelayLink::Impl::greeted(Transport t)
{
    {
        const std::lock_guard l(m_lock);

        if (t == Transport::WebSocket && !m_socket)
        {
            return false; // too late: given up a moment ago
        }

        m_live = t;

        if (t == Transport::WebSocket)
        {
            for (std::string& m : m_waiting)
            {
                m_socket->send(std::move(m));
            }

            m_waiting.clear();
            m_queued = 0;
        }
    }

    m_loop.post(
        [this]
        {
            m_greeting.stop();
            hand();
        });
    Remembered::set(m_opt.url, t);

    if (m_events.opened && !m_silent)
    {
        m_events.opened();
    }

    return true;
}

void RelayLink::Impl::hand()
{
    if (!m_requests || transport().value_or(Transport::WebSocket) == Transport::WebSocket)
    {
        return;
    }

    std::vector<std::string> some;

    {
        const std::lock_guard l(m_lock);
        some.swap(m_waiting);
    }

    for (std::string& m : some)
    {
        m_requests->send(std::move(m));
    }
}

// This transport did not get as far as the first word. The next one, unless the relay itself said no for good.
void RelayLink::Impl::failed(const std::string& why, int status)
{
    if (m_silent || m_over)
    {
        return;
    }

    std::unique_ptr<ws::Client> socket;

    {
        const std::lock_guard l(m_lock);

        if (m_live)
        {
            return; // it had just begun to work
        }

        socket = std::move(m_socket);
    }

    m_greeting.stop();

    if (socket)
    {
        socket->drop();
    }

    m_requests.reset();

    if (m_why.empty() || status >= 400)
    {
        m_why = why;
    }

    const bool last = ++m_tried >= m_opt.transports.size();
    if (last || status == 401 || status == 409)
    {
        Remembered::forget(m_opt.url);
        return ended(m_why);
    }

    m_step = (m_step + 1) % m_opt.transports.size();

    const Transport t = m_opt.transports[m_step];
    if (t == Transport::WebSocket)
    {
        openSocket();
    }
    else
    {
        openRequests(t);
    }
}

void RelayLink::Impl::ended(const std::string& why)
{
    if (m_over.exchange(true) || m_silent)
    {
        return;
    }

    if (m_events.closed)
    {
        m_events.closed(why);
    }
}

void RelayLink::Impl::close()
{
    if (!m_silent.exchange(true))
    {
        ws::Client* socket = nullptr;

        {
            const std::lock_guard l(m_lock);
            socket = m_live == Transport::WebSocket ? m_socket.get() : nullptr;
        }

        if (socket)
        {
            socket->close(); // after what was sent
        }

        m_loop.post(
            [this]
            {
                hand();

                if (!m_requests)
                {
                    return m_loop.stop();
                }

                m_limit.start(std::chrono::seconds(1));
                m_requests->sayGoodbye();
            });
    }

    if (m_thread.joinable() && m_thread.get_id() != std::this_thread::get_id())
    {
        m_thread.join();
    }
}

RelayLink::RelayLink(Options o)
    : d(std::make_unique<Impl>(std::move(o)))
{}

RelayLink::~RelayLink() = default;

void RelayLink::open(Events e)
{
    d->open(std::move(e));
}

void RelayLink::send(std::string message)
{
    d->send(std::move(message));
}

std::size_t RelayLink::queued() const
{
    return d->queued();
}

void RelayLink::close()
{
    d->close();
}

std::optional<Transport> RelayLink::transport() const
{
    return d->transport();
}

} // namespace updraft::desk_net
