#include "RestartCommand.h"

#include "updraft/agent/RestartKeeper.h"

namespace updraft::agent
{

CommandResult RestartCommand::run(const CommandOrder& order)
{
    return CommandResult::unless(plan(order), "queued");
}

std::string RestartCommand::plan(const CommandOrder& order)
{
    if (!m_restarts)
    {
        return "restart-off";
    }

    if (const std::string why = m_restarts->refusal(); !why.empty())
    {
        return why;
    }

    return m_restarts->start(order.command.id, order.by.describe()) ? "" : "start";
}

} // namespace updraft::agent
