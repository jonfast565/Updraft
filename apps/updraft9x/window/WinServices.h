// +--------------------------------------------------------------------------------------------------+
// | File:        WinServices.h                                                                       |
// | Description: NT's services, for the few that an administrator named: how one is, and restarting  |
// |              it with the rights of whoever sits there.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Program.h"

#include <string>
#include <vector>

namespace updraft::win9x
{

// NT's services, for the few that an administrator named: how one is, and restarting it with the rights of whoever sits
// there.
class WinServices
{
public:
    static std::vector<std::string> names(); // sorted; none where this Windows has no services
    static legacy::Program about(const std::string& name);
    static std::string restart(const std::string& name); // "" or why not
};

} // namespace updraft::win9x
