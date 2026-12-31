// +--------------------------------------------------------------------------------------------------+
// | File:        PackageManagers.h                                                                   |
// | Description: Every package manager Updraft can work with, and which of them this system has.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/os_packages/Export.h"
#include "updraft/os_packages/PackageManager.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::os_packages
{

// Every package manager Updraft can work with, and which of them this system has. They live as long as the program.
class UPDRAFT_OS_PACKAGES_EXPORT PackageManagers
{
public:
    static const std::vector<const PackageManager*>& all(); // in the order they are looked for
    static const PackageManager* named(std::string_view name);
    // The owner's choice when its tool is installed; with "auto" the first that is found. `dirs` replaces every one's
    // own folders (tests). Null: none.
    static const PackageManager* detect(const std::string& choice, const std::vector<std::string>& dirs = {});

private:
    static bool here(const PackageManager& manager, const std::vector<std::string>& dirs);
};

} // namespace updraft::os_packages
