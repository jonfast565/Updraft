#include "PackagesCommand.h"

#include "updraft/agent_work/PackageDesk.h"
#include "updraft/agent_work/PackageRunner.h"

namespace updraft::agent
{

std::string PackagesCommand::refusal(const CommandOrder& order) const
{
    return m_packages ? m_packages->refusal(order.command.packages) : "packages-off";
}

bool PackagesCommand::start(const CommandOrder& order)
{
    return m_packages->start(order.command);
}

bool PackagesCommand::waits(const std::string& command) const
{
    return m_packages->runner() && m_packages->runner()->waits(command);
}

} // namespace updraft::agent
