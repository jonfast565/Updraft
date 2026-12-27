// +--------------------------------------------------------------------------------------------------+
// | File:        CommandTarget.h                                                                     |
// | Description: Who a command is aimed at: everybody, some host groups, or named machines.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

namespace updraft::fleet
{

// Who a command is aimed at: everybody, some host groups, or named machines.
struct CommandTarget
{
    bool all = false;
    std::vector<std::string> groups;
    std::vector<std::string> machines;

    bool isEmpty() const { return !all && groups.empty() && machines.empty(); }
};

} // namespace updraft::fleet
