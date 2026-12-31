// +--------------------------------------------------------------------------------------------------+
// | File:        CollectConfig.h                                                                     |
// | Description: Files a signed collect command may ask for.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"

#include <map>
#include <string>
#include <vector>

namespace updraft::agent
{

// Files a signed collect command may ask for. It names an entry; which files that means is the owner's alone.
struct UPDRAFT_AGENT_CONFIG_EXPORT CollectConfig
{
    static constexpr int kMostKib = 2900; // the server keeps 4 MiB of output per command, as base64
    bool enabled = false;
    std::map<std::string, std::vector<std::string>> entries; // name -> absolute paths, * and ? in the file name
    int maxKib = 2048;                                       // compressed; longer logs are cut to their newest part
};

} // namespace updraft::agent
