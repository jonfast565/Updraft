// +--------------------------------------------------------------------------------------------------+
// | File:        RuleOp.h                                                                            |
// | Description: The ways a compliance rule compares a fact with a value.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

namespace updraft::fleet
{

enum class RuleOp
{
    Eq,
    Ne,
    Lt,
    Le,
    Gt,
    Ge,
    VersionGe,
    VersionLt,
    Present,
    Absent,
    VersionGt,
    VersionLe,
    Contains,
    StartsWith,
    PackageGe,
    PackageLt,
    PackageGt,
    PackageLe
}; // as the machine's package manager orders versions

} // namespace updraft::fleet
