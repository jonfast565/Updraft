#include "Server.h"

#include "updraft/live_server/Hub.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <mutex>

using namespace updraft;
using namespace updraft::live;

void Server::start(std::uint16_t port)
{
    Hub::Hooks h;
    h.now = [this](const Hub::Who&, const Hello& hello) -> std::optional<Hub::Now>
    {
        const std::lock_guard l(m_lock);

        if (!m_allowed)
        {
            return std::nullopt;
        }

        Hub::Now n;
        n.key = hello.fields["machine"].asString();

        for (const auto& [topic, version] : hello.topics)
        {
            if (m_versions.contains(topic))
            {
                n.topics[topic] = m_versions[topic];
            }
        }

        return n;
    };

    hub = std::make_unique<Hub>(m_options, std::move(h));
    http::HttpServer::Options o;
    o.port = port;
    const auto onRequest = [this](const http::ResponderPtr& s, const http::Request& r)
    {
        handle(s, r);
    };

    m_http = std::make_unique<http::HttpServer>(o, onRequest);
    std::string err;
    REQUIRE_MESSAGE(m_http->start(&err), err);
}

void Server::set(const std::string& topic, const std::string& version)
{
    {
        const std::lock_guard l(m_lock);
        m_versions[topic] = version;
    }

    if (!hub)
    {
        return;
    }

    const auto change = [&](const Hello& h)
    {
        return h.topics.contains(topic);
    };

    hub->changed("test", change);
}

void Server::handle(const http::ResponderPtr& s, const http::Request& r)
{
    ++asked;

    if (status)
    {
        return s->send(status, "no");
    }

    if (!http::HttpServer::bearerMatches(r, "tok"))
    {
        return s->send(401, "no");
    }

    if (refuseSockets && http::Responder::isUpgrade(r))
    {
        return s->send(refuseSockets, "no");
    }

    if (mute && r.header("accept") == "text/event-stream")
    {
        m_muted.push_back(s->stream(200, { { "Content-Type", "text/event-stream" } }));
        return;
    }

    hub->serve(s, r, { "test", {}, {}, apart, {} });
}
