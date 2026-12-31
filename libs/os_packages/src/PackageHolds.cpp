#include "updraft/os_packages/PackageHolds.h"

#include "updraft/os_packages/PackageManagers.h"

namespace updraft::os_packages
{

std::optional<std::set<std::string>> PackageHolds::now() const
{
    const auto said = m_query.run(m_manager.heldList(), kTimeoutMs);

    return said && said->ok() ? m_manager.heldFrom(said->output) : std::nullopt;
}

void PackageHolds::set(const fleet::PackageRef& installed) const
{
    m_query.run(m_manager.hold(installed), kTimeoutMs);
}

void PackageHolds::lift(const std::string& name) const
{
    m_query.run(m_manager.letGo(name), kTimeoutMs);
}

void PackageHolds::liftAll(const std::set<std::string>& names, const std::string& manager)
{
    const PackageManager* found = names.empty() ? nullptr : PackageManagers::detect(manager);

    if (!found)
    {
        return;
    }

    const PackageHolds holds(*found);
    for (const std::string& name : names)
    {
        holds.lift(name);
    }
}

} // namespace updraft::os_packages
