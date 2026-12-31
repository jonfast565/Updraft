// +--------------------------------------------------------------------------------------------------+
// | File:        Apt.h                                                                               |
// | Description: apt and dpkg: Debian, Ubuntu and what is made from them.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/os_packages/PackageManager.h"

namespace updraft::os_packages
{

// apt and dpkg: Debian, Ubuntu and what is made from them.
class UPDRAFT_OS_PACKAGES_EXPORT Apt : public PackageManager
{
public:
    std::string name() const override { return "apt"; }

    std::string tool() const override { return "apt-get"; }

    bool needsRoot() const override { return true; }

    base::Environment environment() const override;

    Argv install(const Refs& refs, bool downgrade = false) const override;
    Argv remove(const Refs& refs) const override;
    Argv refresh() const override;
    Argv upgrade(const Refs& refs = {}) const override;

    Argv waiting() const override;
    WaitingUpdates waitingFrom(const std::string& output, int exitCode) const override;

    Argv query(const std::string& name) const override;
    std::optional<std::string> versionFrom(const std::string& output, int exitCode,
                                           const std::string& name = {}) const override;
    Argv compare(const std::string& a, const std::string& b) const override;
    std::optional<int> compareFrom(const std::string& output, int exitCode) const override;

    Argv heldList() const override;
    Argv hold(const fleet::PackageRef& installed) const override;
    Argv letGo(const std::string& name) const override;

    Argv removalPreview(const std::vector<std::string>& installed) const override;

protected:
    std::optional<Names> goes(const std::string& output, const std::string& errors) const override;

private:
    static Argv command(bool keepConfig, const Argv& rest);
};

} // namespace updraft::os_packages
