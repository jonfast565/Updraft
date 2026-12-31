// +--------------------------------------------------------------------------------------------------+
// | File:        Winget.h                                                                            |
// | Description: winget: Windows.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/os_packages/PackageManager.h"

namespace updraft::os_packages
{

// winget: Windows. It says what it did by its exit code only, never which version is installed.
class UPDRAFT_OS_PACKAGES_EXPORT Winget : public PackageManager
{
public:
    std::string name() const override { return "winget"; }

    bool oneAtATime() const override { return true; }

    Argv install(const Refs& refs, bool downgrade = false) const override;
    Argv remove(const Refs& refs) const override;
    Argv refresh() const override;
    Argv upgrade(const Refs& refs = {}) const override;
    UpgradeEnd upgradeEnd(int exitCode) const override;

    static std::string appInstallerDir(const std::string& windowsApps); // its folder for SYSTEM
    static std::vector<int> appInstallerVersion(const std::string& folder);

protected:
    std::vector<std::string> ownFolders() const override;
};

} // namespace updraft::os_packages
