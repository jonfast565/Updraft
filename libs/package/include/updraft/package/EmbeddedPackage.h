// +--------------------------------------------------------------------------------------------------+
// | File:        EmbeddedPackage.h                                                                   |
// | Description: Where the package and its signature lie inside a self-extracting installer.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/package/Export.h"

#include <cstdint>

namespace updraft::pkg
{

struct UPDRAFT_PACKAGE_EXPORT EmbeddedPackage
{
    std::int64_t offset = 0;
    std::int64_t size = 0;
    std::int64_t sigOffset = 0; // sigSize 0 = no embedded signature (UDSFX001)
    std::int64_t sigSize = 0;
};

} // namespace updraft::pkg
