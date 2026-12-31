// +--------------------------------------------------------------------------------------------------+
// | File:        DnfFamily.h                                                                         |
// | Description: What dnf and yum take in the same words.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/os_packages/Rpm.h"

namespace updraft::os_packages
{

// What dnf and yum take in the same words.
class UPDRAFT_OS_PACKAGES_EXPORT DnfFamily : public Rpm
{
public:
    Argv install(const Refs& refs, bool downgrade = false) const override;
    Argv remove(const Refs& refs) const override;
    Argv refresh() const override;
    Argv upgrade(const Refs& refs = {}) const override;

protected:
    std::string spec(const fleet::PackageRef& ref) const override; // name-version
};

} // namespace updraft::os_packages
