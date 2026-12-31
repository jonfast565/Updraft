#include "updraft/agent_sessions/TerminalBroker.h"

#include "updraft/agent_run/ExternalInstaller.h"
#include "updraft/agent_sessions/SessionEnding.h"
#include "updraft/base/Platform.h"

#include <utility>

namespace updraft::agent
{

using terminal::HostSession;

TerminalBroker::TerminalBroker(io::Scheduler& scheduler, Options options, Host host)
    : SessionBroker(scheduler, std::move(options.access), std::move(host)),
      m_opt(std::move(options))
{}

TerminalBroker::~TerminalBroker()
{
    forget();
    m_session.reset();
}

std::string TerminalBroker::refusal(const fleet::Command& c) const
{
    if (!m_opt.config.enabled)
    {
        return "terminal-off";
    }

    // One person with a shell can do anything the fleet wants two people for.
    return twoPeople() ? "cosign" : refusedRelay(c.terminal.relay);
}

std::string TerminalBroker::open(const fleet::Command& c)
{
    const auto shell = terminal::Shell::find(m_opt.config.shell, nullptr);

    if (!shell)
    {
        return "no-shell";
    }

    HostSession::Options options = m_opt.session;
    options.shell = *shell;
    options.environment = ExternalInstaller::cleanEnvironment(base::Platform::osName(base::Platform::currentOs()));

    const auto live = [this]
    {
        onLive();
    };

    const auto ended = [this](const HostSession::Summary& s)
    {
        onEnded(s);
    };

    HostSession::Events events;
    events.live = back(live);
    events.ended = back(ended);

    m_session = join<HostSession>(c.terminal, std::move(options), std::move(events), m_opt.config.maxMinutes,
                                  fleet::SessionProof::Use::Terminal);

    return m_session ? "" : "key";
}

void TerminalBroker::onLive()
{
    log(true, who() + " opened one");
    host().notice(who() + " opened a terminal on this computer");
}

// What was typed or shown is never part of this: only how much.
void TerminalBroker::onEnded(const HostSession::Summary& s)
{
    m_session.reset();

    std::string detail;

    if (s.exitCode)
    {
        detail += " with code " + std::to_string(*s.exitCode);
    }

    if (s.started)
    {
        detail += ", " + std::to_string(s.seconds) + " seconds, " + std::to_string(s.typed) + " bytes typed, " +
                  std::to_string(s.printed) + " shown";
    }

    const bool exited = SessionEnding::of(s.reason).applied() && s.reason == "exited";

    ended(s.started, s.reason, detail, "The terminal of " + who() + " has ended", exited ? "" : s.reason);
}

} // namespace updraft::agent
