// +--------------------------------------------------------------------------------------------------+
// | File:        Zypper.h                                                                            |
// | Description: zypper: SUSE's systems.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/os_packages/Rpm.h"

namespace updraft::os_packages
{

// zypper: SUSE's systems.
class UPDRAFT_OS_PACKAGES_EXPORT Zypper : public Rpm
{
public:
    std::string name() const override { return "zypper"; }

    Argv install(const Refs& refs, bool downgrade = false) const override;
    Argv remove(const Refs& refs) const override;
    Argv refresh() const override;
    Argv upgrade(const Refs& refs = {}) const override;

    // It has codes that say "done, and a restart is needed".
    bool succeeded(int exitCode) const override { return exitCode == 0 || exitCode == 102 || exitCode == 103; }

    Argv heldList() const override;
    Argv hold(const fleet::PackageRef& installed) const override;
    Argv letGo(const std::string& name) const override;

protected:
    std::string heldName(const std::string& line) const override; // of "1 | curl | package | (any) |"
};

} // namespace updraft::os_packages
