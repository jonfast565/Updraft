#include "updraft/desk_net/RelayLink.h"

#include "updraft/base/Url.h"
#include "updraft/ws_client/Client.h"

namespace updraft::desk_net {

namespace {

// The grant's relay is a wss (or, on this machine, ws) address; anything else is nowhere to go.
ws::Client::Options optionsOf(const RelayLink::Options &o)
{
    ws::Client::Options c;
    const auto u = base::Url::parse(o.url);
    if (!u || (u->scheme() != "wss" && u->scheme() != "ws")) return c;
    c.url = o.url;
    if (c.url.ends_with('/')) c.url.pop_back();
    c.url += "/v1/desk/" + o.session + (o.role == RelayLink::Role::Agent ? "/agent" : "/viewer");
    c.bearer = o.ticket;
    c.caFile = o.caFile;
    c.binary = true;
    return c;
}

} // namespace

RelayLink::RelayLink(Options o) : m_client(std::make_unique<ws::Client>(optionsOf(o))) {}
RelayLink::~RelayLink() { m_client->close(); }

void RelayLink::open(Events e) { m_client->open({std::move(e.opened), std::move(e.received), std::move(e.closed)}); }
void RelayLink::send(std::string message) { m_client->send(std::move(message)); }
std::size_t RelayLink::queued() const { return m_client->queued(); }
void RelayLink::close() { m_client->close(); }

} // namespace updraft::desk_net
