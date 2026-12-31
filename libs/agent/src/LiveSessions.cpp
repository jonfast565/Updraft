#include "updraft/agent/LiveSessions.h"

#include "updraft/agent/ConsoleUser.h"
#include "updraft/agent/SessionApp.h"
#include "updraft/agent/SessionHelper.h"
#include "updraft/base/Process.h"

#include <utility>

namespace updraft::agent
{

LiveSessions::LiveSessions(const AgentConfig& config, const MachineIdentity& identity, io::Scheduler& scheduler,
                           CommandReports& reports, RelayConnector relay, manage::Machine::Make machine, Host host)
    : m_config(config),
      m_identity(identity),
      m_scheduler(scheduler),
      m_reports(reports),
      m_relay(std::move(relay)),
      m_machine(std::move(machine)),
      m_host(std::move(host))
{}

void LiveSessions::begin()
{
    startDeskBroker();
    startTerminalBroker();
    startManageBroker();
}

std::string LiveSessions::startDesk(const fleet::Command& command, const std::string& envelope,
                                    const fleet::ApprovedBy& by)
{
    return m_desk ? m_desk->start(command, envelope, by) : "desktop-off";
}

std::string LiveSessions::startTerminal(const fleet::Command& command, const fleet::ApprovedBy& by)
{
    return m_terminal ? m_terminal->start(command, by) : "terminal-off";
}

std::string LiveSessions::startManage(const fleet::Command& command, const fleet::ApprovedBy& by)
{
    return m_manage ? m_manage->start(command, by) : "manage-off";
}

bool LiveSessions::active() const
{
    return (m_desk && m_desk->active()) || (m_terminal && m_terminal->active()) || (m_manage && m_manage->active());
}

void LiveSessions::take(const base::Json& tickets)
{
    if (m_tickets.size() > kMaxTickets)
    {
        m_tickets.clear();
    }

    for (const auto& [session, ticket] : tickets.object())
    {
        m_tickets[session] = ticket.asString();
    }
}

std::string LiveSessions::ticketFor(const std::string& session) const
{
    const auto it = m_tickets.find(session);

    return it == m_tickets.end() ? std::string() : it->second;
}

void LiveSessions::describe(fleet::Abilities* out) const
{
    if (m_desk)
    {
        m_desk->describe(out);
    }
}

void LiveSessions::startDeskBroker()
{
    const bool system = m_config.scope == Scope::System;

    if (const std::string why =
            system ? SessionHelper::prepare(m_config.ipcName, m_config.desktop.enabled && m_config.desktop.unattended)
                   : std::string();
        !why.empty())
    {
        m_host.log("warn", "desktop: no session at the sign-in screen: " + why);
    }

    if (!m_config.desktop.enabled)
    {
        return;
    }

    DeskBroker::Options options
    {
        m_config.desktop,
        m_config.report.url,
        m_host.machine(),
        &m_identity,
        m_config.hostGroups,
        [this](const std::string& session)
        {
            return ticketFor(session);
        }
    };

    DeskBroker::Host host;

    host.trust = m_host.trust;

    host.chunk = [this](const std::string& id, const ScriptChunk& c)
    {
        m_reports.output(id, c);
    };

    host.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
    {
        m_reports.ended(id, outcome, code);
    };

    host.log = m_host.record;

    host.changed = [this]
    {
        m_host.event("deskChanged", base::Json::Object());
    };

    host.nobody = &ConsoleUser::nobody;

    host.able = m_host.able;

    host.window = []
    {
        return !SessionApp::program(base::Process::executableDir()).empty();
    };

    host.openApp = [this]
    {
        return SessionApp::start(m_config.scope, m_config.ipcName);
    };

    if (system)
    {
        // an agent of one person's own has no rights beyond theirs
        host.openHelper = [this](const std::string& pass)
        {
            return SessionHelper::start(m_config.ipcName, pass);
        };

        host.attention = &SessionHelper::pressAttention;
        host.lockScreen = &SessionHelper::lockScreen;
    }

    m_desk = std::make_unique<DeskBroker>(m_scheduler, std::move(options), std::move(host));
}

void LiveSessions::startTerminalBroker()
{
    if (!m_config.terminal.enabled)
    {
        return;
    }

    TerminalBroker::Options options
    {
        m_config.terminal,
        m_config.report.url,
        m_host.machine(),
        &m_identity,
        [this](const std::string& session)
        {
            return ticketFor(session);
        },
        m_host.twoPeople,
        m_relay
    };

    TerminalBroker::Host host;

    host.chunk = [this](const std::string& id, const ScriptChunk& c)
    {
        m_reports.output(id, c);
    };

    host.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
    {
        m_reports.ended(id, outcome, code);
    };

    host.log = m_host.record;

    host.notice = [this](const std::string& text)
    {
        m_host.event("sessionNotice", base::Json().set("kind", "terminal").set("text", text));
    };

    m_terminal = std::make_unique<TerminalBroker>(m_scheduler, std::move(options), std::move(host));
}

void LiveSessions::startManageBroker()
{
    if (!m_config.manage.enabled)
    {
        return;
    }

    ManageBroker::Options options
    {
        m_config.manage,
        m_config.report.url,
        m_host.machine(),
        &m_identity,
        [this](const std::string& session)
        {
            return ticketFor(session);
        },
        m_host.twoPeople,
        m_relay,
        m_machine
    };

    ManageBroker::Host host;

    host.chunk = [this](const std::string& id, const ScriptChunk& c)
    {
        m_reports.output(id, c);
    };

    host.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
    {
        m_reports.ended(id, outcome, code);
    };

    host.log = m_host.record;

    host.notice = [this](const std::string& text)
    {
        m_host.event("sessionNotice", base::Json().set("kind", "manage").set("text", text));
    };

    m_manage = std::make_unique<ManageBroker>(m_scheduler, std::move(options), std::move(host));
}

} // namespace updraft::agent
