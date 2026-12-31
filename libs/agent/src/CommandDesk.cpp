#include "updraft/agent/CommandDesk.h"

namespace updraft::agent
{

void CommandDesk::add(std::shared_ptr<CommandHandler> handler)
{
    for (const fleet::CommandAction action : handler->actions())
    {
        m_handlers[action] = handler;
    }
}

CommandResult CommandDesk::run(const CommandOrder& order) const
{
    const auto handler = m_handlers.find(order.command.action);

    return handler == m_handlers.end() ? CommandResult::refused("unknown") : handler->second->run(order);
}

CommandResult CommandDesk::runVerified(const fleet::VerifiedCommand& verified, const std::string& envelope) const
{
    if (!verified.command)
    {
        return CommandResult::refused("unverified");
    }

    return run(CommandOrder
    {
        *verified.command,
        verified.approvedBy,
        envelope
    });
}

} // namespace updraft::agent
