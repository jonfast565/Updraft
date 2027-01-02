#include "updraft/legacy/FilesDesk.h"

#include "Meanwhile.h"
#include "ShownBanner.h"
#include "updraft/base/Crypto.h"
#include "updraft/files/Wire.h"
#include "updraft/fleet/DeskEnding.h"
#include "updraft/fleet/SessionProof.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Signature.h"
#include "updraft/sealed/Handshake.h"

#include <algorithm>
#include <utility>

namespace updraft::legacy
{

using base::Crypto;
using files::HostTalk;
using files::Wire;
using fleet::DeskEnding;
using fleet::SessionProof;
using sealed::Handshake;
using M = files::Messages;

// What is off is refused, never made less: the person who asked would think they have it.
std::string FilesDesk::refusal(const fleet::Command& c) const
{
    if (const std::string why = c.files.change ? m_orders.changeRefusal(c.needsTwo) : std::string(); !why.empty())
    {
        return why == "cosign" ? why : "files-change-off";
    }

    if (!m_state.member.joined())
    {
        return "not-enrolled";
    }

    // no session's key is worked out twice: Desk::refusal
    const auto& used = c.needsTwo ? m_state.commands.usedByTwo : m_state.commands.used;
    const auto it = used.find(c.account);

    return it == used.end() || it->second < c.serial ? "serial" : "";
}

// Not every old system has a clock that counts less than a second.
std::uint64_t FilesDesk::milliseconds() const
{
    Screen* screen = m_host.screen();

    return screen ? screen->milliseconds() : std::uint64_t(std::max<std::int64_t>(0, m_host.uptimeSeconds())) * 1000;
}

void FilesDesk::idle(int ms) const
{
    if (Screen* screen = m_host.screen())
    {
        screen->idle(ms);
    }
}

void FilesDesk::end(const std::string& reason)
{
    m_reason = m_reason.empty() ? reason : m_reason; // the first stands
}

void FilesDesk::received(const std::string& record)
{
    const auto plain = over() ? std::nullopt : m_channel->open(record);

    if (!plain)
    {
        return end("tampered");
    }

    const auto message = Wire::decode(*plain);
    const bool ready = message && std::holds_alternative<M::Ready>(*message);

    if (!message || (ready && m_live))
    {
        return end("protocol");
    }

    m_heard = milliseconds();

    if (const auto* ping = std::get_if<M::Ping>(&*message))
    {
        return m_exchange->say(M::Pong
        {
            ping->stamp
        });
    }

    if (std::holds_alternative<M::Bye>(*message))
    {
        return end("ended-by-viewer");
    }

    if (ready)
    {
        m_live = true;
        m_joined = m_heard;
        m_orders.files().carry(m_account, m_exchange); // known before anything travels
        m_talk->welcome();
        return;
    }

    if (!m_live || !m_talk->received(*message, plain->size()))
    {
        end("protocol");
    }
}

bool FilesDesk::goOn()
{
    const std::uint64_t now = milliseconds();
    Screen* screen = m_host.screen();
    const std::uint64_t gone = m_live ? now - m_joined : 0;

    m_banner.minutes = int((m_longest - std::min(gone, m_longest) + 59999) / 60000);

    if (screen)
    {
        screen->show(m_banner);
        screen->idle(0);
    }

    if ((screen && screen->ended()) || m_orders.files().endAsked())
    {
        end("ended-here");
    }

    if (!m_live && now - m_began > kJoin)
    {
        end("no-viewer");
    }

    if (m_live && gone > m_longest)
    {
        end("expired");
    }

    if (m_live && now - m_heard > kQuiet)
    {
        end("timeout");
    }

    return !over();
}

bool FilesDesk::work()
{
    if (!m_live)
    {
        return false;
    }

    const std::uint64_t until = milliseconds() + kWorks;
    bool busy = true;
    bool did = false;

    while (busy && goOn() && milliseconds() < until)
    {
        const bool answered = m_talk->answer();
        const bool moved = m_orders.files().step() == FileWork::Did::Worked;

        busy = answered || moved;
        did = did || busy;
    }

    m_talk->tell();
    return did;
}

void FilesDesk::serve(DeskLink& link)
{
    const auto still = [this]
    {
        return goOn();
    };

    const Meanwhile meanwhile(m_host, still);

    std::uint64_t answered = milliseconds();
    while (goOn())
    {
        const bool busy = work();
        const std::uint64_t began = milliseconds();
        std::vector<std::string> in;
        const auto turn = link.turn(busy || link.waiting() > 0 ? 0 : kHold, &in);
        const std::uint64_t now = milliseconds();

        link.took(now - began);

        for (const std::string& record : in)
        {
            received(record);
        }

        answered = turn == DeskLink::Turn::Fine ? now : answered;

        if (link.stays() && !busy && in.empty())
        {
            idle(kNap);
        }

        if (turn == DeskLink::Turn::Over || (turn == DeskLink::Turn::Failed && now - answered > kQuiet))
        {
            end("disconnected");
        }
        else if (turn == DeskLink::Turn::Failed)
        {
            idle(250);
        }
    }
}

std::string FilesDesk::counts() const
{
    if (!m_live)
    {
        return {};
    }

    return ", " + DeskEnding::plural(std::int64_t((milliseconds() - m_joined) / 1000), "second") + ", " +
           DeskEnding::plural(m_talk->acts(), "operation");
}

void FilesDesk::begin(const fleet::Command& c, const std::string& by)
{
    HostTalk::Options talk;
    talk.account = c.account;
    talk.by = by;
    talk.change = c.files.change;
    talk.limited = !m_config.folders.empty();
    talk.atOnce = 1;
    talk.seconds = std::uint32_t(m_longest / 1000);
    talk.system = m_host.platform();

    talk.stopping = [this]
    {
        return over();
    };

    m_account = c.account;
    m_talk = std::make_unique<HostTalk>(m_latch, m_orders.files().disk(), m_orders.files().reach(), m_orders.files(),
                                        *m_exchange, std::move(talk));
    m_began = m_heard = milliseconds();
    m_orders.files().opened(by);
}

Desk::End FilesDesk::run(const fleet::Command& c, const fleet::ApprovedBy& by, const std::string& ticket,
                         const Desk::Way& way)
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
            "this computer is too slow: it needs " + std::to_string(m_signing) +
                " seconds to prove which one it is"
        };
    }

    if (ticket.empty())
    {
        return { "failed", "no-viewer", "the session is over already" };
    }

    const State::Member& me = m_state.member;
    const auto keys = Desk::keysFor({ me.key, c.files.session, c.account, c.files.viewerKey, c.serial, me.counter });
    const std::string about =
        SessionProof::text(c.files.session, c.files.viewerKey, keys.publicKey, m_machine, SessionProof::Use::Files);
    auto secure = keys.publicKey.empty() ? std::nullopt : Handshake::host(keys, c.files.viewerKey, about);
    const auto proof = Signature::make(DocumentKind::Session, about, me.key);

    if (!secure || !proof)
    {
        return { "failed", "protocol", DeskEnding::of("protocol").words };
    }

    const std::string name =
        Crypto::toHex(Crypto::hmacSha256("updraft old files link " + c.files.session, me.key.substr(0, 32)))
            .substr(0, 32);

    const auto post = [&](const base::Json& body, int* status, base::Json* answer)
    {
        return way.relay(c.files.session, body, status, answer);
    };

    DeskLink::Standing standing;

    if (way.open)
    {
        standing.open = [&]
        {
            return way.open(c.files.session, name, ticket);
        };

        standing.seconds = [this]
        {
            return m_host.uptimeSeconds();
        };
    }

    DeskLink link(post, name, ticket, std::move(standing));

    files::Exchange::Events events;

    events.send = [this, &link](const std::string& plain)
    {
        link.send(m_channel->seal(plain));
    };

    events.wake = [] {};

    m_channel.emplace(std::move(secure->channel));
    m_exchange = std::make_shared<files::Exchange>(m_latch, std::move(events));
    m_longest = std::uint64_t(std::min(c.files.minutes, m_config.maxMinutes)) * 60 * 1000;

    m_banner =
    {
        by.describe(), c.files.change ? "look at and change this computer's files" : "look at this computer's files",
        secure->code, 0
    };

    begin(c, by.describe());
    link.send(Handshake::encode({ keys.publicKey, me.key.substr(32), proof->signature }));
    m_host.working(by.describe() + " has this computer's files open");

    {
        std::optional<ShownBanner> shown;
        if (Screen* screen = m_host.screen())
        {
            shown.emplace(*screen);
        }

        serve(link);
    }

    if (m_live)
    {
        m_exchange->say(M::Bye
        {
            m_reason
        });
    }

    link.goodbye();
    m_exchange->close();
    m_orders.files().carry({}, nullptr);
    m_orders.files().opened({});

    const DeskEnding ending = DeskEnding::of(m_reason);

    return { ending.outcome, ending.code(), ending.words + counts() };
}

} // namespace updraft::legacy
