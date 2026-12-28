#include "updraft/desk_net/RelayLink.h"

#include "Remembered.h"
#include "RequestLink.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Url.h"
#include "updraft/io/SystemProxy.h"
#include "updraft/live/Transports.h"
#include "updraft/ws_client/Client.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>

namespace updraft::desk_net
{

using live::Transport;

// The WebSocket has a thread of its own and its messages go straight through; everything else happens on this one's
// loop.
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

        const auto url = base::Url::parse(m_opt.url);
        if (!url || !(m_tls || url->scheme() == "ws"))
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

        const auto callback = [this]
        {
            failed("unreachable", 0);
        };

        m_greeting.setCallback(callback);

        const auto stopLoop = [this]
        {
            m_loop.stop();
        };

        m_limit.setCallback(stopLoop);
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

        const auto path = [this]
        {
            start();
        };

        m_loop.post(path);

        const auto work = [this]
        {
            m_loop.run();
            m_requests.reset();
        };

        m_thread = std::thread(work);
    }

    void send(std::string message)
    {
        const std::lock_guard guard(m_lock);

        if (m_live == Transport::WebSocket)
        {
            return m_socket->send(std::move(message));
        }

        m_queued += message.size();
        m_waiting.push_back(std::move(message));

        const auto path = [this]
        {
            hand();
        };

        m_loop.post(path);
    }

    std::size_t queued() const
    {
        const std::lock_guard guard(m_lock);

        return m_queued + (m_live == Transport::WebSocket ? m_socket->queued() : 0);
    }

    std::optional<Transport> transport() const
    {
        const std::lock_guard guard(m_lock);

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
    // m_rest: the address after its scheme; empty: none
    std::string m_link;
    std::string m_rest;
    bool m_tls = false;
    Events m_events;
    io::EventLoop m_loop;
    io::CurlHttpClient m_http;
    io::Timer m_greeting;
    io::Timer m_limit;
    std::unique_ptr<RequestLink> m_requests;
    std::size_t m_step = 0;
    std::size_t m_tried = 0;
    std::string m_why;         // the first failure; a refusal is worth more
    mutable std::mutex m_lock; // m_socket, m_live, m_waiting and m_queued
    std::unique_ptr<ws::Client> m_socket;
    std::optional<Transport> m_live;
    std::vector<std::string> m_waiting; // sent before there was a connection, or not yet seen by the loop
    std::size_t m_queued = 0;
    std::atomic<bool> m_silent{ false };
    std::atomic<bool> m_over{ false };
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
        const auto it = std::ranges::find(m_opt.transports, *known);
        if (it != m_opt.transports.end())
        {
            m_step = std::size_t(it - m_opt.transports.begin());
        }
    }

    const Transport transport = m_opt.transports[m_step];
    if (transport == Transport::WebSocket)
    {
        openSocket();
    }
    else
    {
        openRequests(transport);
    }
}

void RelayLink::Impl::openSocket()
{
    ws::Client::Options options;
    options.url = (m_tls ? "wss" : "ws") + m_rest;
    options.bearer = m_opt.ticket;
    options.caFile = m_opt.caFile;
    options.binary = true;

    options.headers =
    {
        {
            live::Parcel::kLink,
            m_link
        }
    };

    m_greeting.start(m_opt.greeting);

    auto socket = std::make_unique<ws::Client>(std::move(options));
    ws::Client* client = socket.get();

    {
        const std::lock_guard guard(m_lock);

        m_socket = std::move(socket);
    }

    ws::Client::Events events;

    // A relay from before there was a choice says no first word: there, being accepted has to do.
    events.opened = [this, client]
    {
        if (client->answered(live::Parcel::kLink).empty())
        {
            greeted(Transport::WebSocket);
        }
    };

    events.received = [this, client](std::string m)
    {
        if (transport())
        {
            return m_events.received(std::move(m));
        }

        client->send({}); // the first word, and the answer that says it came through
        greeted(Transport::WebSocket);
    };

    events.closed = [this, client, turn = m_tried](const std::string& why)
    {
        auto path = [this, turn, why, status = client->status()]
        {
            if (turn != m_tried)
            {
                return;
            }

            transport() ? ended("disconnected") : failed(why, status == 101 ? 0 : status);
        };

        m_loop.post(std::move(path));
    };

    client->open(std::move(events));
}

void RelayLink::Impl::openRequests(Transport t)
{
    m_greeting.stop();

    RequestLink::Events events;

    events.opened = [this, t]
    {
        greeted(t);
    };

    events.received = [this](std::string m)
    {
        if (!m_silent)
        {
            m_events.received(std::move(m));
        }
    };

    events.closed = [this, turn = m_tried](int status)
    {
        auto path = [this, turn, status]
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
        };

        m_loop.post(std::move(path));
    };

    events.confirmed = [this](std::size_t bytes)
    {
        const std::lock_guard guard(m_lock);

        m_queued -= bytes;
    };

    events.said = [this]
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
        std::move(events));
    m_requests->open(t);
}

// On the WebSocket's thread or the loop's. What was sent meanwhile goes out before anything that is sent from now on.
bool RelayLink::Impl::greeted(Transport t)
{
    {
        const std::lock_guard guard(m_lock);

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

    const auto path = [this]
    {
        m_greeting.stop();
        hand();
    };

    m_loop.post(path);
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
        const std::lock_guard guard(m_lock);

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
        const std::lock_guard guard(m_lock);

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

    const Transport transport = m_opt.transports[m_step];
    if (transport == Transport::WebSocket)
    {
        openSocket();
    }
    else
    {
        openRequests(transport);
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
            const std::lock_guard guard(m_lock);

            socket = m_live == Transport::WebSocket ? m_socket.get() : nullptr;
        }

        if (socket)
        {
            socket->close(); // after what was sent
        }

        const auto path = [this]
        {
            hand();

            if (!m_requests)
            {
                return m_loop.stop();
            }

            m_limit.start(std::chrono::seconds(1));
            m_requests->sayGoodbye();
        };

        m_loop.post(path);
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
