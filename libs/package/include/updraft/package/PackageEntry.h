// +--------------------------------------------------------------------------------------------------+
// | File:        PackageEntry.h                                                                      |
// | Description: One file or folder in a package, with its size and mode.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/package/Export.h"

#include <cstdint>
#include <string>

namespace updraft::pkg
{

struct UPDRAFT_PACKAGE_EXPORT PackageEntry
{
    std::string path;
    std::int64_t size = 0;
    int mode = 0;
    bool isDir = false;
};

} // namespace updraft::pkg
