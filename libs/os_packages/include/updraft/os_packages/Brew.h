// +--------------------------------------------------------------------------------------------------+
// | File:        Brew.h                                                                              |
// | Description: Homebrew: a user's own, on a Mac or on Linux.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/os_packages/PackageManager.h"

namespace updraft::os_packages
{

// Homebrew: a user's own, on a Mac or on Linux.
class UPDRAFT_OS_PACKAGES_EXPORT Brew : public PackageManager
{
public:
    std::string name() const override { return "brew"; }

    bool refusesRoot() const override { return true; }

    bool takesVersions() const override { return false; }

    base::Environment environment() const override;

    Argv install(const Refs& refs, bool downgrade = false) const override;
    Argv remove(const Refs& refs) const override;
    Argv refresh() const override;
    Argv upgrade(const Refs& refs = {}) const override;

    Argv query(const std::string& name) const override;
    std::optional<std::string> versionFrom(const std::string& output, int exitCode,
                                           const std::string& name = {}) const override;

protected:
    std::vector<std::string> ownFolders() const override; // its prefixes, which its owner can write to
};

} // namespace updraft::os_packages
