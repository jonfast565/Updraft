#include "Restarts.h"

#include "updraft/base/Json.h"
#include "updraft/legacy/Restarter.h"

#include <chrono>

namespace updraft::legacy
{

Restarts::Restarts(Common& common)
    : m_common(common)
{}

void Restarts::open()
{
    const std::string planned = m_common.state.restart.plan;

    if (m_common.config.restart.enabled && m_common.host.restarter())
    {
        m_plan.emplace(m_common.config.restart, m_common.host.restarter()->may(), around());

        if (!planned.empty())
        {
            m_plan->resume(planned);
        }

        return;
    }

    if (planned.empty())
    {
        return;
    }

    const auto refused = [this](const std::string& id)
    {
        m_common.commands->tell(id, { "refused", "restart-off" });
    };

    fleet::RestartPlan::abandon(planned, refused); // turned off since
    save({});
}

fleet::RestartPlan::Host Restarts::around()
{
    fleet::RestartPlan::Host host;

    host.now = [this]
    {
        return m_common.host.now();
    };

    host.boot = [this]
    {
        return BootMark{ {}, m_common.host.uptimeMilliseconds() };
    };

    host.restart = [this]
    {
        m_common.host.working("Restarting this computer");
        return m_common.host.restarter()->restart();
    };

    host.busy = []
    {
        return std::string(); // one thing after the other: nothing else runs now
    };

    host.line = [](const std::string&, std::int64_t, const std::string&) {};

    host.result = [this](const std::string& id, const std::string& outcome, const std::string& code, const std::string&)
    {
        m_common.commands->tell(id, { outcome, code });
    };

    host.save = [this](const std::string& plan)
    {
        save(plan);
    };

    host.changed = [] {};
    return host;
}

Commands::Outcome Restarts::order(const fleet::Command& command, const fleet::ApprovedBy& by)
{
    if (!m_plan)
    {
        return { "refused", "restart-off" };
    }

    if (const std::string why = m_plan->refusal(); !why.empty())
    {
        return { "refused", why };
    }

    m_common.state.restart = {};
    m_plan->start(command.id, by.describe());
    return { "applied", "queued" };
}

std::optional<Commands::Outcome> Restarts::control(const fleet::JobControl& job)
{
    if (!m_plan || !m_plan->holds(job.command))
    {
        return std::nullopt;
    }

    const bool stopped = job.op == fleet::JobControl::Op::Stop && m_plan->cancel(job.command);

    return stopped ? Commands::Outcome{ "applied", "" } : Commands::Outcome{ "refused", "not-stoppable" };
}

bool Restarts::isDue() const
{
    const auto next = m_plan ? m_plan->next() : std::nullopt;

    return next && (m_common.host.now() >= *next || warns());
}

bool Restarts::warns() const
{
    const State::Restart& told = m_common.state.restart;

    return m_plan && m_plan->warns() && !told.heard &&
           (!told.at || m_common.host.now() - *told.at >= std::chrono::seconds(kEvery));
}

void Restarts::look()
{
    if (!m_plan || !m_plan->planned())
    {
        return;
    }

    m_plan->tick();

    if (warns())
    {
        warn();
    }
}

void Restarts::warn()
{
    State::Restart& told = m_common.state.restart;

    told.at = m_common.host.now();

    if (!m_common.host.canTell())
    {
        return save(told.plan);
    }

    Host::Notice notice;
    notice.who = m_plan->by();
    notice.title = "This computer restarts at " + Common::when(m_plan->due());
    notice.text = "Save your work and quit your programs.";
    notice.yes = m_plan->canPostpone() ? "Postpone 1 Hour" : "";
    notice.seconds = kStands;

    const Host::Heard heard = m_common.host.tell(notice);

    told.heard = heard != Host::Heard::Nobody;

    if (heard == Host::Heard::Yes && m_plan->postpone(m_plan->due() + std::chrono::hours(1)).empty())
    {
        told = { told.plan, false, std::nullopt }; // it is warned of again
    }

    save(told.plan);
}

std::string Restarts::words() const
{
    return m_plan && m_plan->planned() ? Common::when(m_plan->due()) + ", by " + m_plan->by() : std::string();
}

void Restarts::save(const std::string& plan)
{
    m_common.state.restart.plan = plan;

    if (plan.empty())
    {
        m_common.state.restart = {};
    }

    std::string why;

    m_common.file.save(m_common.state, &why); // if not, the restart is reported as if it was never asked for
}

} // namespace updraft::legacy
