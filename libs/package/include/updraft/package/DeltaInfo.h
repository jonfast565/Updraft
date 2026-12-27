// +--------------------------------------------------------------------------------------------------+
// | File:        DeltaInfo.h                                                                         |
// | Description: What a delta's header says: the hashes of both packages, the target's size and the  |
// |              window.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/package/Export.h"

#include <cstdint>
#include <string>

namespace updraft::pkg
{

struct UPDRAFT_PACKAGE_EXPORT DeltaInfo
{
    std::string baseSha256; // lower-case hex
    std::string targetSha256;
    std::int64_t targetSize = 0;
    int windowLog = 0;
};

} // namespace updraft::pkg
