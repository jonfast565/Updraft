// +--------------------------------------------------------------------------------------------------+
// | File:        Command.h                                                                           |
// | Description: A command line split into the program and its arguments.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <climits>
#include <string>
#include <vector>

namespace updraft::uds
{

struct Command
{
    std::string program;
    std::vector<std::string> args;

    static bool split(const std::string& cmd, Command* out, std::string* err);
};

} // namespace updraft::uds
