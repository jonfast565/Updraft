// +--------------------------------------------------------------------------------------------------+
// | File:        ProductPolicy.h                                                                     |
// | Description: A product's part of the policy: channel targets, recalled versions, pins, overrides |
// |              and install schedules.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Version.h"
#include "updraft/model/ChannelTarget.h"
#include "updraft/model/Export.h"
#include "updraft/model/InstallSchedule.h"

#include <map>
#include <set>
#include <string>

namespace updraft
{

struct UPDRAFT_MODEL_EXPORT ProductPolicy
{
    std::map<std::string, ChannelTarget> channels; // "stable" -> target
    std::set<std::string> recalled;                // version strings without build metadata
    std::map<std::string, base::Version> pins;     // "machine:<id>" | "host-group:<g>"
    std::map<std::string, std::map<std::string, base::Version>> platformOverrides; // platform -> channel -> version
    std::map<std::string, InstallSchedule> schedules; // "host-group:<g>" -> when its machines may install

    bool isRecalled(const base::Version& v) const { return recalled.count(v.withoutBuild().toString()) > 0; }
};

} // namespace updraft
