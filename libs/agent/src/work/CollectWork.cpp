#include "CollectWork.h"

#include "updraft/agent/BundleRunner.h"

namespace updraft::agent
{

bool CollectWork::holds(const WorkRef& work) const
{
    return !work.job && m_bundles && m_bundles->runs(work.command);
}

WorkAnswer CollectWork::stop(const WorkRef&)
{
    m_bundles->cancel();
    return {};
}

std::string CollectWork::inTheWay() const
{
    return m_bundles && !m_bundles->idle() ? "a file collection" : "";
}

} // namespace updraft::agent
