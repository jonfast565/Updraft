#include "updraft/desk_helper/OfferedSession.h"

#include "updraft/base/Crypto.h"

namespace updraft::desk_helper
{

using base::Crypto;
using base::Json;

desk::HostSession::Options OfferedSession::options(const client::DeskOffer& offer)
{
    const fleet::DesktopGrant& grant = offer.command.desktop;
    desk::HostSession::Options o;
    o.session = grant.session;
    o.viewerKey = grant.viewerKey;
    o.scope = grant.scope;
    o.macros = offer.macros;
    o.maxFps = offer.fps;
    o.hold = offer.hold;
    o.longest = std::chrono::minutes(offer.minutes);
    o.machineId = offer.machineId;
    return o;
}

void OfferedSession::start(desk::HostSession* session, const fleet::DesktopGrant& grant, const Json& approvedBy)
{
    desk::HostSession::Identity me
    {
        Crypto::fromBase64(approvedBy["machine_key"].asString(), 32).value_or(""),
        Crypto::fromBase64(approvedBy["signature"].asString(), 64).value_or("")
    };

    desk_net::RelayLink::Options l;
    l.url = grant.relay;
    l.session = grant.session;
    l.role = desk_net::RelayLink::Role::Agent;
    l.ticket = approvedBy["ticket"].asString();
    session->start(std::move(me), std::make_unique<desk_net::RelayLink>(std::move(l)));
}

Json OfferedSession::summary(const desk::HostSession::Summary& s)
{
    return Json()
        .set("reason", s.reason)
        .set("seconds", s.seconds)
        .set("keys", s.keys)
        .set("clicks", s.clicks)
        .set("characters", s.characters);
}

} // namespace updraft::desk_helper
