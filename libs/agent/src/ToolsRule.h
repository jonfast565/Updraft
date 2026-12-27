// +--------------------------------------------------------------------------------------------------+
// | File:        ToolsRule.h                                                                         |
// | Description: How to tell that one hypervisor's guest tools run: their processes and Windows      |
// |              service.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

namespace updraft::agent
{

struct ToolsRule
{
    const char* hypervisor;
    std::vector<std::string> processes;
    const char* windowsService;
};

} // namespace updraft::agent
