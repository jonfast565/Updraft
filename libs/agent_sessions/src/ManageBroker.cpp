#include "updraft/agent_sessions/ManageBroker.h"

#include "updraft/base/Platform.h"
#include "updraft/machine_care/ManagedSystem.h"

#include <utility>

namespace updraft::agent
{

using manage::HostSession;

ManageBroker::ManageBroker(io::Scheduler& scheduler, Options options, Host host)
    : SessionBroker(scheduler, std::move(options.access), std::move(host)),
      m_opt(std::move(options))
{
    if (!m_opt.machine)
    {
        m_opt.machine = ManagedSystem::here();
    }
}

ManageBroker::~ManageBroker()
{
    forget();
    m_session.reset();
}

// Control that is off is refused, never made less: the operator would think they have it.
std::string ManageBroker::refusal(const fleet::Command& c) const
{
    if (!m_opt.config.enabled)
    {
        return "manage-off";
    }

    if (c.manage.control && !m_opt.config.control)
    {
        return "manage-control-off";
    }

    if (c.manage.control && twoPeople())
    {
        return "cosign"; // one person would do alone what is wanted from two
    }

    const std::string why = refusedRelay(c.manage.relay);

    return why.empty() && !m_opt.machine ? "unsupported" : why;
}

std::string ManageBroker::open(const fleet::Command& c)
{
    HostSession::Options options = m_opt.session;
    options.system = base::Platform::osName(base::Platform::currentOs());
    options.control = c.manage.control;
    options.machine = m_opt.machine;

    const auto live = [this]
    {
        onLive();
    };

    const auto acted = [this](const HostSession::Acted& a)
    {
        onActed(a);
    };

    const auto ended = [this](const HostSession::Summary& s)
    {
        onEnded(s);
    };

    HostSession::Events events;
    events.live = back(live);
    events.acted = back(acted);
    events.ended = back(ended);

    m_session = join<HostSession>(c.manage, std::move(options), std::move(events), m_opt.config.maxMinutes,
                                  fleet::SessionProof::Use::Manage);

    return m_session ? "" : "key";
}

void ManageBroker::onLive()
{
    log(true, who() + " opened them");
    host().notice(who() + " opened this computer's services and logs");
}

void ManageBroker::onActed(const HostSession::Acted& a)
{
    log(a.code.empty(), who() + ": " + a.what + (a.code.empty() ? "" : ": not done (" + a.code + ")"));
}

void ManageBroker::onEnded(const HostSession::Summary& s)
{
    m_session.reset();

    std::string detail;

    if (s.started)
    {
        detail = ", " + std::to_string(s.seconds) + " seconds, " + std::to_string(s.acts) +
                 (s.acts == 1 ? " action" : " actions");
    }

    ended(s.started, s.reason, detail, who() + " closed this computer's services and logs", s.reason);
}

} // namespace updraft::agent
