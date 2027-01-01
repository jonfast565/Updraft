// +--------------------------------------------------------------------------------------------------+
// | File:        Product.h                                                                           |
// | Description: A product an old client looks after, with its channel, install mode and health      |
// |              check.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/model/InstallSchedule.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

struct UPDRAFT_LEGACY_EXPORT Product
{
    bool self = false;   // this client itself
    bool chosen = false; // from the catalogue (State::chosen), not from the settings
    bool own = false;    // self, and no settings name it: it is here because its package is granted (OwnProduct)
    std::string name;
    std::string channel = "stable";
    std::string tagPrefix = "v";          // release folder = tagPrefix + version
    bool automatic = false;               // install_mode "auto": installs without being asked
    InstallSchedule schedule;             // its own instead of the settings'
    std::vector<std::string> healthCheck; // a program and its arguments, run after an install; it has to end with 0
    int healthCheckSeconds = 60;
};

} // namespace updraft::legacy
