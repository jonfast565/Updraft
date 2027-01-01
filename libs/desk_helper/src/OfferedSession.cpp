#include "updraft/desk_helper/OfferedSession.h"

#include "updraft/base/Crypto.h"

namespace updraft::desk_helper
{

using base::Crypto;
using base::Json;

desk::HostSession::Options OfferedSession::options(const client::DeskOffer& offer)
{
    const fleet::DesktopGrant& grant = offer.command.desktop;
    desk::HostSession::Options options;
    options.session = grant.session;
    options.viewerKey = grant.viewerKey;
    options.scope = offer.control() ? desk::Scope::Control : desk::Scope::View;
    options.whyNotControl = offer.whyNotControl;
    options.whyNotSound = offer.whyNotSound;
    options.whyNotMicrophone = offer.whyNotMicrophone;
    options.macros = offer.macros;
    options.maxFps = offer.fps;
    options.hold = offer.hold;
    options.longest = std::chrono::minutes(offer.minutes);
    options.machineId = offer.machineId;

    return options;
}

void OfferedSession::start(desk::HostSession* session, const fleet::DesktopGrant& grant, const Json& approvedBy)
{
    desk::HostSession::Identity me
    {
        Crypto::fromBase64(approvedBy["machine_key"].asString(), 32).value_or(""),
        Crypto::fromBase64(approvedBy["signature"].asString(), 64).value_or("")
    };

    desk_net::RelayLink::Options options;
    options.url = grant.relay;
    options.session = grant.session;
    options.role = desk_net::RelayLink::Role::Agent;
    options.ticket = approvedBy["ticket"].asString();

    session->start(std::move(me), std::make_unique<desk_net::RelayLink>(std::move(options)));
}

void OfferedSession::note(client::DeskClient::Doing* doing, desk::SoundLine line, bool on)
{
    bool* const what[] = { &doing->hears, &doing->listens, &doing->speaks };

    *what[std::size_t(line)] = on;
}

Json OfferedSession::summary(const desk::HostSession::Summary& s)
{
    return Json()
        .set("reason", s.reason)
        .set("seconds", s.seconds)
        .set("keys", s.keys)
        .set("clicks", s.clicks)
        .set("characters", s.characters)
        .set("controlled", s.controlled)
        .set("heard", s.sound[std::size_t(desk::SoundLine::Machine)])
        .set("listened", s.sound[std::size_t(desk::SoundLine::Room)])
        .set("spoke", s.sound[std::size_t(desk::SoundLine::Voice)]);
}

} // namespace updraft::desk_helper
