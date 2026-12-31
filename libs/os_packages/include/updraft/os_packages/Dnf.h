// +--------------------------------------------------------------------------------------------------+
// | File:        Dnf.h                                                                               |
// | Description: dnf 4 and 5: Fedora and Red Hat's systems.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/os_packages/DnfFamily.h"

namespace updraft::os_packages
{

// dnf 4 and 5: Fedora and Red Hat's systems.
class UPDRAFT_OS_PACKAGES_EXPORT Dnf : public DnfFamily
{
public:
    std::string name() const override { return "dnf"; }

    Argv waiting() const override;
    WaitingUpdates waitingFrom(const std::string& output, int exitCode) const override;

    // Its versionlock plugin.
    Argv heldList() const override;
    Argv hold(const fleet::PackageRef& installed) const override;
    Argv letGo(const std::string& name) const override;

    std::string holdsNeed() const override { return "python3-dnf-plugin-versionlock"; }

protected:
    std::string heldName(const std::string& line) const override;

private:
    static std::string nameIn4(const std::string& line); // curl of "curl-0:7.76.1-43.el9.*"
    static std::string nameIn5(const std::string& line); // of "Package name: curl"
};

} // namespace updraft::os_packages
