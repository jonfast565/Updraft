// +--------------------------------------------------------------------------------------------------+
// | File:        TaskFiles.h                                                                         |
// | Description: The class TaskFiles                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cmath>
#include <string>

namespace updraft::uds
{

struct TaskFiles
{
    std::string service; // linux: .service, macos: .plist, windows: ""
    std::string timer;   // linux only
};

} // namespace updraft::uds
