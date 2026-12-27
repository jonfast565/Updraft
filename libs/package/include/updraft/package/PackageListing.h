// +--------------------------------------------------------------------------------------------------+
// | File:        PackageListing.h                                                                    |
// | Description: What a package holds, read without extracting it.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/package/Export.h"
#include "updraft/package/PackageEntry.h"
#include "updraft/package/PackageInfo.h"

#include <cstdint>
#include <vector>

namespace updraft::pkg
{

struct UPDRAFT_PACKAGE_EXPORT PackageListing
{
    PackageInfo info;
    std::vector<PackageEntry> entries; // payload entries (paths relative to payload/)
    bool hasUninstallScript = false;
    std::int64_t payloadBytes = 0;
};

} // namespace updraft::pkg
