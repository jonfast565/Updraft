// +--------------------------------------------------------------------------------------------------+
// | File:        OpenPrograms.h                                                                      |
// | Description: Which programs are open right now, by where their file is.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/Export.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::agent
{

// Which programs are open right now, by where their file is.
class UPDRAFT_AGENT_RUN_EXPORT OpenPrograms
{
public:
    // Whether any program in this folder, or this one program, is running: an application or one of its helpers.
    static bool under(const std::string& folder) { return !in(folder).empty(); }

    // Their process numbers. A program whose file was replaced since still counts on Linux and Windows.
    static std::vector<std::int64_t> in(const std::string& folder);

    // The path of one that is running there, other than the process `but`; "" when none is.
    static std::string first(const std::string& folder, std::int64_t but);

private:
    static std::string comparable(std::string path);
};

} // namespace updraft::agent
