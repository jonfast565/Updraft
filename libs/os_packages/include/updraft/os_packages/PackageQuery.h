// +--------------------------------------------------------------------------------------------------+
// | File:        PackageQuery.h                                                                      |
// | Description: Asks a package manager's tools something that changes nothing, and waits for the    |
// |              answer.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Process.h"
#include "updraft/os_packages/Export.h"
#include "updraft/os_packages/PackageManager.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::os_packages
{

// Asks a package manager's tools something that changes nothing, and waits for the answer.
class UPDRAFT_OS_PACKAGES_EXPORT PackageQuery
{
public:
    // `dirs` replaces the tools' own folders (tests).
    explicit PackageQuery(const PackageManager& manager, std::vector<std::string> dirs = {})
        : m_manager(manager),
          m_dirs(std::move(dirs))
    {}

    // The installed version of one package: "" when not installed, nothing when the tool cannot say.
    std::optional<std::string> installed(const std::string& name) const;
    // a < b by the package manager's own rules; nothing when it cannot tell.
    std::optional<bool> older(const std::string& a, const std::string& b) const;
    std::optional<int> waiting() const; // how many updates there still are

    // Runs one of the manager's commands to its end; nothing when there is none, its tool isn't here, or it broke off.
    std::optional<base::Process::Outcome> run(const PackageManager::Argv& argv, int timeoutMs = 60000) const;

private:
    const PackageManager& m_manager;
    std::vector<std::string> m_dirs;
};

} // namespace updraft::os_packages
