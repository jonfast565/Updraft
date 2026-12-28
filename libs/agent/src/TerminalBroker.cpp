#include "updraft/agent/TerminalBroker.h"

#include "updraft/agent/ExternalInstaller.h"
#include "updraft/agent/SessionEnding.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Url.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

using terminal::HostSession;

TerminalBroker::TerminalBroker(io::Scheduler& scheduler, Options options, Host host)
    : m_scheduler(scheduler),
      m_opt(std::move(options)),
      m_host(std::move(host))
{}

TerminalBroker::~TerminalBroker()
{
    ++*m_turn;
    m_session.reset();
}

std::string TerminalBroker::start(const fleet::Command& c, const fleet::ApprovedBy& by)
{
    const std::string who = by.describe();
    std::string why = refusal(c);

    if (why.empty())
    {
        why = open(c);
    }

    if (!why.empty())
    {
        m_host.log("warn", "terminal: " + who + " asked for one: refused (" + why + ")");
        return why;
    }

    m_id = c.id;
    m_who = who;
    return {};
}

// What the owner's settings allow. Nothing in a command can change them.
std::string TerminalBroker::refusal(const fleet::Command& c) const
{
    if (!m_opt.config.enabled)
    {
        return "terminal-off";
    }

    // One person with a shell can do anything the fleet wants two people for.
    if (m_opt.twoPeople())
    {
        return "cosign";
    }

    const auto relay = base::Url::parse(c.terminal.relay);
    const auto server = base::Url::parse(m_opt.reportUrl);
    if (!relay || !server || server->host().empty() || relay->host() != server->host())
    {
        return "relay-host";
    }

    if (m_session)
    {
        return "busy";
    }

    return m_opt.connect ? "" : "unsupported";
}

std::string TerminalBroker::open(const fleet::Command& c)
{
    using fleet::SessionProof;
    const fleet::TerminalGrant& grant = c.terminal;
    const auto shell = terminal::Shell::find(m_opt.config.shell, nullptr);

    if (!shell)
    {
        return "no-shell";
    }

    if (!m_opt.identity || !m_opt.identity->joined())
    {
        return "key";
    }

    HostSession::Options options = m_opt.session;
    options.session = grant.session;
    options.viewerKey = grant.viewerKey;
    options.machineId = m_opt.machineId;
    options.shell = *shell;
    options.environment = ExternalInstaller::cleanEnvironment(base::Platform::osName(base::Platform::currentOs()));
    options.limits.longest = std::chrono::minutes(std::min(grant.minutes, m_opt.config.maxMinutes));
    HostSession::Events events;
    const int turn = ++*m_turn;

    events.live = [this, turn]
    {
        const auto when = [this]
        {
            onLive();
        };

        later(turn, when);
    };

    events.ended = [this, turn](const HostSession::Summary& s)
    {
        auto when = [this, s]
        {
            onEnded(s);
        };

        later(turn, std::move(when));
    };

    m_session = std::make_unique<HostSession>(std::move(options), std::move(events));

    const std::string text = SessionProof::text(grant.session, grant.viewerKey, m_session->publicKey(), m_opt.machineId,
                                                SessionProof::Use::Terminal);

    m_session->start({ m_opt.identity->key(), m_opt.identity->sign(DocumentKind::Session, text) },
                     m_opt.connect(grant.relay, grant.session, m_opt.ticket(grant.session)));
    return {};
}

void TerminalBroker::later(int turn, std::function<void()> f)
{
    auto path = [now = m_turn, turn, f = std::move(f)]
    {
        if (*now == turn)
        {
            f();
        }
    };

    m_scheduler.post(std::move(path));
}

void TerminalBroker::onLive()
{
    m_host.log("info", "terminal: " + m_who + " opened one");
    m_host.notice(m_who + " opened a terminal on this computer");
}

// What was typed or shown is never part of this: only how much.
void TerminalBroker::onEnded(const HostSession::Summary& s)
{
    m_session.reset();

    const SessionEnding& ending = SessionEnding::of(s.reason);
    std::string detail = ending.words;

    if (s.exitCode)
    {
        detail += " with code " + std::to_string(*s.exitCode);
    }

    if (s.started)
    {
        detail += ", " + std::to_string(s.seconds) + " seconds, " + std::to_string(s.typed) + " bytes typed, " +
                  std::to_string(s.printed) + " shown";
    }

    m_host.log(ending.applied() ? "info" : "warn",
               "terminal: " + m_who + ": " + (s.started ? "ended" : "did not start") + ", " + detail);

    if (s.started)
    {
        m_host.notice("The terminal of " + m_who + " has ended");
    }

    const std::string id = std::exchange(m_id, {});

    m_host.chunk(id, { 1, "out", detail + "\n" });
    m_host.result(id, ending.outcome, ending.applied() && s.reason == "exited" ? "" : s.reason);
}

} // namespace updraft::agent
