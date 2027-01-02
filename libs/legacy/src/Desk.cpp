#include "updraft/legacy/Desk.h"

#include "Meanwhile.h"
#include "ShownBanner.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/fleet/SessionProof.h"
#include "updraft/legacy/DeskSession.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Signature.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Crypto;
using fleet::DesktopGrant;
using fleet::DeskEnding;
using sealed::Handshake;

Handshake::KeyPair Desk::keysFor(const Seed& s)
{
    std::string text = "updraft old desk key v1";

    for (const std::string& part :
    {
        std::string(s.session), std::string(s.account), std::string(s.viewerKey), std::to_string(s.serial),
        std::to_string(s.counter)
    })
    {
        text += "\n" + std::to_string(part.size()) + ":" + part;
    }

    return Handshake::KeyPair::of(Crypto::hmacSha256(text, s.secret.substr(0, 32)));
}

std::string Desk::what(bool control)
{
    return control ? "see and control this screen" : "see this screen";
}

std::string Desk::whyNoControl(const fleet::Command& c) const
{
    if (c.desktop.scope != DesktopGrant::Scope::Control)
    {
        return "view-only";
    }

    return m_config.control ? m_host.screen()->problem(true) : "control-off";
}

// What the owner's settings and this system allow. The relay's address in the command is not used: the session goes
// through the fleet's own server, like all that this client says.
std::string Desk::refusal(const fleet::Command& c) const
{
    if (!m_config.enabled)
    {
        return "desktop-off";
    }

    Screen* screen = m_host.screen();

    if (!screen)
    {
        return "view-unsupported";
    }

    if (!m_state.member.joined())
    {
        return "not-enrolled";
    }

    // Commands::take remembers a serial before anything runs, and takes only higher ones: no session's key is worked
    // out twice.
    const auto& used = c.needsTwo ? m_state.commands.usedByTwo : m_state.commands.used;
    if (const auto it = used.find(c.account); it == used.end() || it->second < c.serial)
    {
        return "serial";
    }

    return screen->problem(false);
}

std::string Desk::asked(const fleet::Command& c, const fleet::ApprovedBy& by)
{
    if (m_config.ask)
    {
        const bool control = m_whyNot.empty();

        m_host.working("Waiting for an answer");

        const Screen::Answer answer = m_host.screen()->ask({ by.describe(), what(control), 30, control });
        if (answer == Screen::Answer::OnlySeeing)
        {
            m_whyNot = "only-see";
        }
        else if (answer != Screen::Answer::Allowed)
        {
            return answer == Screen::Answer::Silent ? "no-answer" : "denied";
        }
    }

    if (c.expires <= m_host.now())
    {
        return "expired";
    }

    return m_host.screen()->problem(false); // it may have been locked meanwhile
}

std::optional<Desk::End> Desk::turnedAway(const fleet::Command& c, const fleet::ApprovedBy& by,
                                          const std::string& ticket)
{
    if (const std::string why = refusal(c); !why.empty())
    {
        return End
        {
            "refused",
            why,
            why
        };
    }

    if (m_signing >= kTooSlow)
    {
        return End
        {
            "refused",
            "view-unsupported",
            "this computer is too slow: it needs " + std::to_string(m_signing) + " seconds for a signature"
        };
    }

    if (ticket.empty())
    {
        return End
        {
            "failed",
            "no-viewer",
            "the session is over already"
        };
    }

    m_whyNot = whyNoControl(c);

    if (const std::string why = asked(c, by); !why.empty())
    {
        return End
        {
            "refused",
            why,
            why == "denied"      ? "it was refused at this machine"
            : why == "no-answer" ? "nobody answered"
            : why == "expired"   ? "the request had expired"
                                 : why
        };
    }

    return std::nullopt;
}

Desk::End Desk::run(const fleet::Command& c, const fleet::ApprovedBy& by, const std::string& ticket, const Way& way)
{
    if (const std::optional<End> ending = turnedAway(c, by, ticket))
    {
        return *ending;
    }

    const DesktopGrant& grant = c.desktop;
    const State::Member& me = m_state.member;
    const auto keys = keysFor({ me.key, grant.session, c.account, grant.viewerKey, c.serial, me.counter });
    const std::string about = fleet::SessionProof::text(grant.session, grant.viewerKey, keys.publicKey, m_machine);
    auto secure = keys.publicKey.empty() ? std::nullopt : Handshake::host(keys, grant.viewerKey, about);
    const auto proof = Signature::make(DocumentKind::Session, about, me.key);

    if (!secure || !proof)
    {
        return { "failed", "protocol", DeskEnding::of("protocol").words };
    }

    Screen& screen = *m_host.screen();
    const std::string link =
        Crypto::toHex(Crypto::hmacSha256("updraft old desk link " + grant.session, me.key.substr(0, 32))).substr(0, 32);

    const auto post = [&](const base::Json& body, int* status, base::Json* answer)
    {
        return way.relay(grant.session, body, status, answer);
    };

    DeskLink::Standing standing;

    if (way.open)
    {
        standing.open = [&]
        {
            return way.open(grant.session, link, ticket);
        };

        standing.seconds = [this]
        {
            return m_host.uptimeSeconds();
        };
    }

    DeskLink line(post, link, ticket, std::move(standing));

    DeskSession::Options options;
    options.control = m_whyNot.empty();
    options.whyNotControl = m_whyNot;
    options.maxFps = m_config.maxFps;
    const int minutes = std::min(grant.minutes, m_config.maxMinutes);
    options.longest = std::uint64_t(minutes) * 60 * 1000;

    const auto sendRecord = [&line](std::string record)
    {
        line.send(std::move(record));
    };

    const auto isWaiting = [&line]
    {
        return line.waiting();
    };

    DeskSession session(screen, options, std::move(secure->channel), screen.milliseconds(), { sendRecord, isWaiting });

    line.send(Handshake::encode({ keys.publicKey, me.key.substr(32), proof->signature }));
    m_host.working("Showing this screen to " + by.describe());
    serve(session, line, { by.describe(), what(false), secure->code, minutes });

    const DeskEnding ending = DeskEnding::of(session.reason());

    return { ending.outcome, ending.code(), ending.words + session.counts(screen.milliseconds()).text() };
}

void Desk::serve(DeskSession& session, DeskLink& link, const Screen::Banner& banner)
{
    Screen& screen = *m_host.screen();
    const ShownBanner shown(screen);

    const auto alive = [&]
    {
        Screen::Banner otherBanner = banner;
        otherBanner.what = what(session.controls());
        otherBanner.minutes = int((session.left(screen.milliseconds()) + 59999) / 60000);

        screen.show(otherBanner);
        session.tick(screen.milliseconds());
        return !session.over();
    };

    const auto goOn = [&]
    {
        screen.idle(0);
        return alive();
    };

    std::uint64_t answered = screen.milliseconds();
    std::uint64_t took = 0;
    {
        const Meanwhile meanwhile(m_host, goOn);

        while (alive())
        {
            // On a slow computer a request takes longer than the picture: then it is worth to have more in it.
            session.draw(screen.milliseconds(), std::clamp(int(took / 2), DeskSession::kReading, 1500), link.most());

            const std::uint64_t began = screen.milliseconds();
            std::vector<std::string> in;
            const auto turn = link.turn(session.pause(began), &in);
            const std::uint64_t now = screen.milliseconds();

            took = now - began;
            link.took(took);

            for (const std::string& record : in)
            {
                session.received(record, now);
            }

            if (turn == DeskLink::Turn::Over)
            {
                session.end("disconnected");
            }

            if (turn == DeskLink::Turn::Fine)
            {
                answered = now;
            }

            const bool failed = turn == DeskLink::Turn::Failed;

            if (failed && now - answered > kLost)
            {
                session.end("disconnected");
            }

            // Once in each turn: the other programs, and the pointer the viewer has moved, need it before the next
            // look.
            screen.idle(failed ? 250 : link.stays() ? std::min(session.pause(now), kNap) : 0);
        }
    }

    session.finish(screen.milliseconds());
    link.goodbye();
}

} // namespace updraft::legacy
