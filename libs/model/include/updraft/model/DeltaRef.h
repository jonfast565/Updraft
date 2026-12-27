// +--------------------------------------------------------------------------------------------------+
// | File:        DeltaRef.h                                                                          |
// | Description: A binary delta that turns the package of `from` into this artifact's package (see   |
// |              package/Delta.h).                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Version.h"
#include "updraft/model/Export.h"

#include <cstdint>
#include <string>

namespace updraft
{

// A binary delta that turns the package of `from` into this artifact's package (see package/Delta.h).
struct UPDRAFT_MODEL_EXPORT DeltaRef
{
    base::Version from;
    std::string asset;
    std::int64_t size = 0;
    std::string sha256; // of the .udelta asset
};

} // namespace updraft
