#include "VmCommand.h"

#include "updraft/agent_work/VmDesk.h"

namespace updraft::agent
{

std::string VmCommand::refusal(const CommandOrder& order) const
{
    return m_vms ? m_vms->refusal(order.command.vms) : "vms-off";
}

bool VmCommand::start(const CommandOrder& order)
{
    return m_vms->start(order.command);
}

} // namespace updraft::agent
