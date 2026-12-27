// +--------------------------------------------------------------------------------------------------+
// | File:        RateLimit.h                                                                         |
// | Description: How many requests GitHub still allows, and when that starts over.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/github/Export.h"

#include <optional>

namespace updraft
{

struct UPDRAFT_GITHUB_EXPORT RateLimit
{
    int limit = -1; // -1 = unknown
    int remaining = -1;
    std::optional<base::TimePoint> reset;
};

} // namespace updraft
