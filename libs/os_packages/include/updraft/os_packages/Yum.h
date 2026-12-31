// +--------------------------------------------------------------------------------------------------+
// | File:        Yum.h                                                                               |
// | Description: yum: Red Hat's systems before 8.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/os_packages/DnfFamily.h"

namespace updraft::os_packages
{

// yum: Red Hat's systems before 8. It writes its locks in another way than dnf, and those systems are no longer
// supported: so it has no holds here.
class UPDRAFT_OS_PACKAGES_EXPORT Yum : public DnfFamily
{
public:
    std::string name() const override { return "yum"; }
};

} // namespace updraft::os_packages
