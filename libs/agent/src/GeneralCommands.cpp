#include "updraft/agent/GeneralCommands.h"

namespace updraft::agent
{

CommandResult GeneralCommands::run(const CommandOrder& order)
{
    if (order.command.action == fleet::CommandAction::CheckNow)
    {
        m_host.checkNow();
    }
    else
    {
        m_host.setPaused(order.command.action == fleet::CommandAction::Pause);
    }

    return CommandResult::applied();
}

} // namespace updraft::agent
