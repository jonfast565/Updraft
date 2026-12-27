// +--------------------------------------------------------------------------------------------------+
// | File:        OpenPrograms.h                                                                      |
// | Description: Which programs are open right now, by where their file is.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::agent
{

// Which programs are open right now, by where their file is.
class UPDRAFT_AGENT_EXPORT OpenPrograms
{
public:
    // Whether any program in this folder is running, such as an application or one of its helpers.
    static bool under(const std::string& folder) { return !in(folder).empty(); }

    // Their process numbers. A program whose file was replaced since still counts on Linux and Windows.
    static std::vector<std::int64_t> in(const std::string& folder);

private:
    static std::string comparable(std::string path);
};

} // namespace updraft::agent
