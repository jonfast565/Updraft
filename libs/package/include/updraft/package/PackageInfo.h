// +--------------------------------------------------------------------------------------------------+
// | File:        PackageInfo.h                                                                       |
// | Description: What package.json says: format version, product, version and platform.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/package/Export.h"

#include <string>

namespace updraft::pkg
{

struct UPDRAFT_PACKAGE_EXPORT PackageInfo
{
    int formatVersion = 1;
    std::string product;
    std::string version;
    std::string platform; // e.g. "linux-x64"
};

} // namespace updraft::pkg
