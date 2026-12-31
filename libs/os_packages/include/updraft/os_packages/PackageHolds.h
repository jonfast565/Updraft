// +--------------------------------------------------------------------------------------------------+
// | File:        PackageHolds.h                                                                      |
// | Description: Keeps packages at their version by the package manager's own means, so that the     |
// |              system's nightly updates leave alone what the policy pins.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/os_packages/Export.h"
#include "updraft/os_packages/PackageManager.h"
#include "updraft/os_packages/PackageQuery.h"
#include "updraft/rule_lang/PackageRef.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::os_packages
{

// Keeps packages at their version by the package manager's own means, so that the system's nightly updates leave alone
// what the policy pins. Whose hold it is only the agent's own notes say (PackageRunner): the tools don't tell.
class UPDRAFT_OS_PACKAGES_EXPORT PackageHolds
{
public:
    explicit PackageHolds(const PackageManager& manager, std::vector<std::string> dirs = {})
        : m_manager(manager),
          m_query(manager, std::move(dirs))
    {}

    // The packages that are held now, whoever did it; nothing when the tool doesn't say.
    std::optional<std::set<std::string>> now() const;
    // Holds the version that is installed, or lifts a hold. Neither says whether it worked: ask now().
    void set(const fleet::PackageRef& installed) const;
    void lift(const std::string& name) const;
    // Lifts all of these, for an agent that is being removed.
    static void liftAll(const std::set<std::string>& names, const std::string& manager);

private:
    static constexpr int kTimeoutMs = 120000;

    const PackageManager& m_manager;
    PackageQuery m_query;
};

} // namespace updraft::os_packages
