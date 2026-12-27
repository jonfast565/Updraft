// +--------------------------------------------------------------------------------------------------+
// | File:        BuildOptions.h                                                                      |
// | Description: How a package is built: the compression, its level, and progress that can stop it.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/package/Export.h"

#include <cstdint>
#include <functional>

namespace updraft::pkg
{

struct UPDRAFT_PACKAGE_EXPORT BuildOptions
{
    enum class Compression
    {
        Zstd,
        Gzip
    };
    int compressionLevel = 9;
    Compression compression = Compression::Zstd; // what is read tells by itself
    std::function<bool(std::int64_t done, std::int64_t total)>
        progress; // how much of the payload is in it; false stops, and nothing is left
};

} // namespace updraft::pkg
