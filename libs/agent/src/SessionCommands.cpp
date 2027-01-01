#include "updraft/agent/SessionCommands.h"

#include "updraft/agent_sessions/LiveSessions.h"

namespace updraft::agent
{

CommandResult SessionCommands::run(const CommandOrder& order)
{
    return CommandResult::unless(start(order), "started");
}

std::string SessionCommands::start(const CommandOrder& order)
{
    if (order.command.action == fleet::CommandAction::Terminal)
    {
        return m_sessions ? m_sessions->startTerminal(order.command, order.by) : "terminal-off";
    }

    if (order.command.action == fleet::CommandAction::Manage)
    {
        return m_sessions ? m_sessions->startManage(order.command, order.by) : "manage-off";
    }

    if (order.command.action == fleet::CommandAction::Files)
    {
        return m_sessions ? m_sessions->startFiles(order.command, order.by) : "files-off";
    }

    return m_sessions ? m_sessions->startDesk(order.command, order.envelope, order.by) : "desktop-off";
}

} // namespace updraft::agent
