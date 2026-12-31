// +--------------------------------------------------------------------------------------------------+
// | File:        Distribution.h                                                                      |
// | Description: The distributions whose packages an agent reports, and how their /etc/os-release    |
// |              names a release.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/PackageVersion.h"

namespace updraft::osv
{

// The distributions whose packages an agent reports, and how their /etc/os-release names a release.
struct Distribution
{
    using Scheme = fleet::PackageVersion::Scheme;

    const char* ecosystem;
    const char* before;
    const char* after;
    Scheme scheme;
};

} // namespace updraft::osv
