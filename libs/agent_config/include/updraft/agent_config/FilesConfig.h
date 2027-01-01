// +--------------------------------------------------------------------------------------------------+
// | File:        FilesConfig.h                                                                       |
// | Description: This machine's files for the console and for approved file jobs.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// This machine's files for the console and for approved file jobs. Off until the owner turns it on.
struct UPDRAFT_AGENT_CONFIG_EXPORT FilesConfig
{
    static constexpr int kMostFolders = 64;
    static constexpr int kMostAtOnce = 16;
    static constexpr int kMostGib = 1024;

    bool enabled = false;             // look around and get them
    bool change = false;              // also send, copy, move, rename and delete
    std::vector<std::string> folders; // only what is in these; none: all disks
    int atOnce = 4;                   // operations beside each other
    int maxMinutes = 60;              // of a session
    int maxGib = 16;                  // in one operation
};

} // namespace updraft::agent
