#include "PackagesWork.h"

#include "updraft/agent_work/PackageDesk.h"
#include "updraft/agent_work/PackageRunner.h"

namespace updraft::agent
{

bool PackagesWork::holds(const WorkRef& work) const
{
    return !work.job && m_packages && m_packages->runner() && m_packages->runner()->runs(work.command);
}

std::string PackagesWork::inTheWay() const
{
    return m_packages && m_packages->runner() && !m_packages->runner()->idle() ? "the package manager" : "";
}

} // namespace updraft::agent
