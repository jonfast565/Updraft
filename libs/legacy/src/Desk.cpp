#include "updraft/legacy/Desk.h"

#include "updraft/base/Crypto.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/legacy/DeskSession.h"
#include "updraft/model/Signatures.h"

#include <algorithm>
#include <utility>

namespace updraft::legacy
{

using base::Crypto;
using fleet::DesktopGrant;
using fleet::DeskEnding;
using sealed::Handshake;

namespace
{

// While a session runs, whatever waits for the network lets the system and the person go on, and stops when the session is over.
class Meanwhile
{
public:
    Meanwhile(Host& host, std::function<bool()> goOn)
        : m_host(host)
    {
        host.during(std::move(goOn));
    }

    ~Meanwhile() { m_host.during({}); }

    Meanwhile(const Meanwhile&) = delete;
    Meanwhile& operator=(const Meanwhile&) = delete;

private:
    Host& m_host;
};

class ShownBanner
{
public:
    explicit ShownBanner(Screen& s)
        : m_screen(s)
    {}

    ~ShownBanner() { m_screen.hide(); }

    ShownBanner(const ShownBanner&) = delete;
    ShownBanner& operator=(const ShownBanner&) = delete;

private:
    Screen& m_screen;
};

bool controls(const fleet::Command& c)
{
    return c.desktop.scope == DesktopGrant::Scope::Control;
}

} // namespace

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

std::string Desk::what(const fleet::Command& c)
{
    return controls(c) ? "see and control this screen" : "see this screen";
}

// What the owner's settings and this system allow. The relay's address in the command is not used: the session goes through the fleet's
// own server, like all that this client says.
std::string Desk::refusal(const fleet::Command& c) const
{
    if (!m_config.enabled)
    {
        return "desktop-off";
    }

    if (controls(c) && !m_config.control)
    {
        return "control-off";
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

    // Commands::take remembers a serial before anything runs, and takes only higher ones: no session's key is worked out twice.
    const auto& used = c.needsTwo ? m_state.commands.usedByTwo : m_state.commands.used;
    if (const auto it = used.find(c.account); it == used.end() || it->second < c.serial)
    {
        return "serial";
    }

    return screen->problem(controls(c));
}

std::string Desk::asked(const fleet::Command& c, const fleet::ApprovedBy& by)
{
    if (m_config.ask)
    {
        m_host.working("Waiting for an answer");

        const Screen::Answer a = m_host.screen()->ask({ by.describe(), what(c) });
        if (a != Screen::Answer::Allowed)
        {
            return a == Screen::Answer::Silent ? "no-answer" : "denied";
        }
    }

    if (c.expires <= m_host.now())
    {
        return "expired";
    }

    return m_host.screen()->problem(controls(c)); // it may have been locked meanwhile
}

Desk::End Desk::run(const fleet::Command& c, const fleet::ApprovedBy& by, const std::string& ticket, const Relay& relay)
{
    if (const std::string why = refusal(c); !why.empty())
    {
        return { "refused", why, why };
    }

    if (m_signing >= kTooSlow)
    {
        return
        {
            "refused", "view-unsupported",
            "this computer is too slow: it needs " + std::to_string(m_signing) + " seconds for a signature"
        };
    }

    if (ticket.empty())
    {
        return { "failed", "no-viewer", "the session is over already" };
    }

    if (const std::string why = asked(c, by); !why.empty())
    {
        return
        {
            "refused", why,
            why == "denied"      ? "it was refused at this machine"
            : why == "no-answer" ? "nobody answered"
            : why == "expired"   ? "the request had expired"
                                 : why
        };
    }

    const DesktopGrant& g = c.desktop;
    const State::Member& me = m_state.member;
    const auto keys = keysFor({ me.key, g.session, c.account, g.viewerKey, c.serial, me.counter });
    const std::string about = fleet::SessionProof::text(g.session, g.viewerKey, keys.publicKey, m_machine);
    auto secure = keys.publicKey.empty() ? std::nullopt : Handshake::host(keys, g.viewerKey, about);
    const auto proof = Signature::make(DocumentKind::Session, about, me.key);

    if (!secure || !proof)
    {
        return { "failed", "protocol", DeskEnding::of("protocol").words };
    }

    Screen& screen = *m_host.screen();
    const std::string link =
        Crypto::toHex(Crypto::hmacSha256("updraft old desk link " + g.session, me.key.substr(0, 32))).substr(0, 32);
    DeskLink line(
        [&](const base::Json& body, int* status, base::Json* answer)
        {
            return relay(g.session, body, status, answer);
        },
        link, ticket);
    DeskSession::Options o;
    o.control = controls(c);
    o.maxFps = m_config.maxFps;
    const int minutes = std::min(g.minutes, m_config.maxMinutes);
    o.longest = std::uint64_t(minutes) * 60 * 1000;
    DeskSession session(screen, o, std::move(secure->channel), screen.milliseconds(),
                        {
                            [&line](std::string record)
                            {
                                line.send(std::move(record));
                            },
                            [&line]
                            {
                                return line.waiting();
                            }
                        });
    line.send(Handshake::encode({ keys.publicKey, me.key.substr(32), proof->signature }));
    m_host.working("Showing this screen to " + by.describe());
    serve(session, line, { by.describe(), what(c), secure->code, minutes });

    const DeskEnding e = DeskEnding::of(session.reason());
    return { e.outcome, e.code(), e.words + session.counts(screen.milliseconds()).text() };
}

void Desk::serve(DeskSession& session, DeskLink& link, const Screen::Banner& banner)
{
    Screen& screen = *m_host.screen();
    const ShownBanner shown(screen);
    const auto goOn = [&]
    {
        Screen::Banner b = banner;
        b.minutes = int((session.left(screen.milliseconds()) + 59999) / 60000);
        screen.show(b);
        screen.idle(0);
        session.tick(screen.milliseconds());
        return !session.over();
    };

    std::uint64_t answered = screen.milliseconds(), took = 0;
    {
        const Meanwhile meanwhile(m_host, goOn);

        while (goOn())
        {
            // On a slow computer a request takes longer than the picture: then it is worth to have more in it.
            session.draw(screen.milliseconds(), std::clamp(int(took / 2), DeskSession::kReading, 1500), link.most());
            const std::uint64_t began = screen.milliseconds();
            std::vector<std::string> in;
            const auto turn = link.turn(kHold, &in);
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

            if (turn != DeskLink::Turn::Failed)
            {
                continue;
            }

            if (now - answered > kLost)
            {
                session.end("disconnected");
            }
            else
            {
                screen.idle(250);
            }
        }
    }

    session.finish(screen.milliseconds());
    link.goodbye();
}

} // namespace updraft::legacy
