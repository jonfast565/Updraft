// +--------------------------------------------------------------------------------------------------+
// | File:        Pkgman.h                                                                            |
// | Description: pkgman: Haiku.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/os_packages/PackageManager.h"

namespace updraft::os_packages
{

// pkgman: Haiku.
class UPDRAFT_OS_PACKAGES_EXPORT Pkgman : public PackageManager
{
public:
    std::string name() const override { return "pkgman"; }

    bool needsRoot() const override { return true; }

    bool takesVersions() const override { return false; }

    Argv install(const Refs& refs, bool downgrade = false) const override;
    Argv remove(const Refs& refs) const override;
    Argv refresh() const override;
    Argv upgrade(const Refs& refs = {}) const override;

    // It lists every package whose name has `name` in it.
    Argv query(const std::string& name) const override;
    std::optional<std::string> versionFrom(const std::string& output, int exitCode,
                                           const std::string& name = {}) const override;

    // It has no dry run, but it lists the changes and asks before it makes them. It must never be asked without this
    // answer, because its default is yes.
    Argv removalPreview(const std::vector<std::string>& installed) const override;
    std::string previewAnswer() const override;

    bool previewed(int exitCode) const override { return exitCode == 1; } // always, after a "no"

protected:
    std::optional<Names> goes(const std::string& output, const std::string& errors) const override;
};

} // namespace updraft::os_packages
