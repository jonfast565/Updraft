// +--------------------------------------------------------------------------------------------------+
// | File:        ProductRecord.h                                                                     |
// | Description: What the state database knows of a product: its folder, channel, installed and      |
// |              previous version.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/state/Export.h"

#include <optional>
#include <string>

namespace updraft
{

struct UPDRAFT_STATE_EXPORT ProductRecord
{
    std::string name;
    std::string installDir;
    std::string channel = "stable";
    std::string installedVersion;
    std::string previousVersion;
    std::string state = "idle";
    std::optional<base::TimePoint> updatedAt;
};

} // namespace updraft
