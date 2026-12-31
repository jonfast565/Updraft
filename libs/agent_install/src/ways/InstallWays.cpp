#include "InstallWays.h"

namespace updraft::agent
{

InstallWays::InstallWays(const InstallWay::Tools& tools)
    : m_tools(tools),
      m_package(m_tools),
      m_vendor(m_tools),
      m_feature(m_tools),
      m_removal(m_tools),
      m_ownUpdate(m_tools)
{}

InstallWay& InstallWays::of(const InstallJob& job)
{
    if (job.spec.kind == "uninstall")
    {
        return m_removal;
    }

    if (m_tools.host.isInOwnPackage(job.spec.product))
    {
        return m_feature;
    }

    if (job.artifact.external())
    {
        return m_vendor;
    }

    const ProductConfig* config = m_tools.host.productConfig(job.spec.product);

    return config && config->self ? static_cast<InstallWay&>(m_ownUpdate) : m_package;
}

} // namespace updraft::agent
