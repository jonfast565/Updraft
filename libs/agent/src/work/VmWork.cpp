#include "VmWork.h"

#include "updraft/agent_work/VmDesk.h"
#include "updraft/agent_work/VmRunner.h"

namespace updraft::agent
{

bool VmWork::holds(const WorkRef& work) const
{
    return !work.job && m_vms && m_vms->runner() && m_vms->runner()->runs(work.command);
}

std::string VmWork::inTheWay() const
{
    return m_vms && m_vms->runner() && !m_vms->runner()->idle() ? "work on a virtual machine" : "";
}

} // namespace updraft::agent
