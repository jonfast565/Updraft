// +--------------------------------------------------------------------------------------------------+
// | File:        Release.h                                                                           |
// | Description: A GitHub release with its tag, its flags and its files.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/github/Export.h"
#include "updraft/github/ReleaseAsset.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

struct UPDRAFT_GITHUB_EXPORT Release
{
    std::int64_t id = 0;
    std::string tag;
    std::string name;
    bool draft = false;
    bool prerelease = false;
    std::optional<base::TimePoint> publishedAt;
    std::vector<ReleaseAsset> assets;

    const ReleaseAsset* asset(std::string_view name) const;
};

} // namespace updraft
