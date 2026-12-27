// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseAsset.h                                                                      |
// | Description: One file of a GitHub release, with its size and where to download it.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/github/Export.h"

#include <cstdint>
#include <string>

namespace updraft
{

struct UPDRAFT_GITHUB_EXPORT ReleaseAsset
{
    std::int64_t id = 0;
    std::string name;
    std::int64_t size = 0;
    std::string contentType;
    std::string apiUrl;             // .../releases/assets/{id}; use with Accept: application/octet-stream
    std::string browserDownloadUrl; // public repos only
};

} // namespace updraft
