#include "FetchCommand.h"

#include "updraft/agent/FetchDesk.h"

namespace updraft::agent
{

std::string FetchCommand::refusal(const CommandOrder& order) const
{
    return m_fetches ? m_fetches->refusal(order.command.fetch) : "downloads-off";
}

bool FetchCommand::start(const CommandOrder& order)
{
    m_fetches->start(order.command.id, order.command.fetch);
    return true;
}

bool FetchCommand::waits(const std::string& command) const
{
    return m_fetches->waits(command);
}

} // namespace updraft::agent
