// +--------------------------------------------------------------------------------------------------+
// | File:        PackageLimits.h                                                                     |
// | Description: How large a package may be once unpacked, in bytes, entries and script size.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/package/Export.h"

#include <cstdint>

namespace updraft::pkg
{

struct UPDRAFT_PACKAGE_EXPORT PackageLimits
{
    std::int64_t maxTotalBytes = std::int64_t(8) << 30; // decompressed size of everything
    int maxEntries = 200000;
    std::int64_t maxScriptBytes = 4 << 20; // each .udsc
};

} // namespace updraft::pkg
