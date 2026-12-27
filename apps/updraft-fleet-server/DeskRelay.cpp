#include "DeskRelay.h"

#include "updraft/base/Crypto.h"

using updraft::desk_relay::Relay;
using updraft::desk_relay::RelayServer;
using updraft::fleet::Command;

bool DeskRelay::start(const Options& o, const updraft::http::HttpServer::Options& http, std::string* err)
{
    if (!o.on && o.port < 0)
    {
        return true;
    }

    if (!o.url.empty() && !updraft::fleet::DesktopGrant::validRelay(o.url))
    {
        *err = "--desk-url must be a wss address";
        return false;
    }

    if (!Relay::mayListen(http, err))
    {
        return false;
    }

    RelayServer::Options r;
    m_agentKey = r.agentKey = updraft::base::Crypto::randomBytes(32);
    r.offers = o.offers;
    m_viewerKey = r.viewerKey = updraft::base::Crypto::randomBytes(32);
    m_relay = std::make_unique<Relay>(r);
    m_shared = o.on;
    m_tls = !http.tlsCert.empty();
    m_url = o.url;

    if (o.port < 0)
    {
        return true;
    }

    r.bindAddress = http.bindAddress;
    r.port = std::uint16_t(o.port);
    r.tlsCert = http.tlsCert;
    r.tlsKey = http.tlsKey;
    m_door = std::make_unique<RelayServer>(std::move(r), *m_relay);

    if (m_door->start(err))
    {
        return true;
    }

    stop();
    return false;
}

bool DeskRelay::serve(const updraft::http::ResponderPtr& s, const updraft::http::Request& r)
{
    if (!m_shared || !Relay::owns(r))
    {
        return false;
    }

    m_relay->serve(s, r);
    return true;
}

void DeskRelay::exchange(const std::string& session, const updraft::base::Json& body,
                         std::function<void(int, updraft::base::Json)> done)
{
    using updraft::base::Json;
    const auto parcel = updraft::live::Parcel::parse(body["parcel"].asString());
    const auto hold = body["hold"].integer();

    if (!m_relay || !parcel || !hold || *hold < 0)
    {
        return done(m_relay ? 400 : 404, Json().set("ok", false));
    }

    m_relay->exchange(
    {
        session,
        body["link"].asString(),
        body["ticket"].asString(),
        *parcel,
        std::chrono::milliseconds(std::min<std::int64_t>(*hold, 20000)),
        [done = std::move(done)](int status, const std::string& text)
        {
            done(status, status == 200 ? Json().set("parcel", text) : Json().set("ok", false));
        }
    });
}

std::string DeskRelay::refusal(const Command& c, updraft::base::TimePoint now) const
{
    const auto* grant = c.sessionGrant();

    if (!grant)
    {
        return {};
    }

    if (!m_relay)
    {
        return "this server has no relay for live sessions (--desk)";
    }

    if (c.expires > now + kLongestWait)
    {
        return "a command for a live session may wait for at most a day";
    }

    return m_relay->hasRoomFor(grant->session) ? ""
                                               : "too many sessions are open or waiting, or this one was sent before";
}

// The session may be joined until the command expires, and last as long as it says from then.
void DeskRelay::admit(const Command& c, const Holder& by)
{
    const auto* grant = c.sessionGrant();

    if (!m_relay || !grant)
    {
        return;
    }

    m_holders[grant->session] = by;
    m_relay->allow(grant->session, c.expires + std::chrono::minutes(grant->minutes + 1));
}

std::string DeskRelay::ticket(const std::string& session, const Holder& who) const
{
    const auto it = m_holders.find(session);
    return m_relay && it != m_holders.end() && it->second == who && m_relay->has(session)
               ? updraft::fleet::RelayTicket::viewer(m_viewerKey, session)
               : std::string();
}

std::string DeskRelay::machineTicket(const std::string& session) const
{
    return m_relay && m_relay->has(session) ? updraft::fleet::RelayTicket::agent(m_agentKey, session) : std::string();
}

void DeskRelay::recheck(const std::function<bool(const Holder&)>& stillAllowed)
{
    std::erase_if(m_holders,
                  [&](const auto& h)
                  {
                      if (!m_relay || !m_relay->has(h.first))
                      {
                          return true;
                      }

                      if (stillAllowed(h.second))
                      {
                          return false;
                      }

                      m_relay->end(h.first);
                      return true;
                  });
}

updraft::base::Json DeskRelay::describe(std::uint16_t serverPort) const
{
    updraft::base::Json o;
    o.set("enabled", on());

    if (!on())
    {
        return o;
    }

    o.set("scheme", scheme()).set("port", int(m_door ? ownPort() : serverPort));

    if (!m_url.empty())
    {
        o.set("url", m_url);
    }

    return o;
}
