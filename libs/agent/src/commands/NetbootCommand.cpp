#include "NetbootCommand.h"

#include "updraft/agent_work/NetbootDesk.h"

namespace updraft::agent
{

std::string NetbootCommand::refusal(const CommandOrder& order) const
{
    return m_netboot ? m_netboot->refusal(order.command.netboot) : "netboot-off";
}

bool NetbootCommand::start(const CommandOrder& order)
{
    return m_netboot->start(order.command);
}

} // namespace updraft::agent
