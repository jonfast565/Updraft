// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptCommand.h                                                                     |
// | Description: How a command of a setup script is run, and what is special about its arguments.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScriptCall.h"

#include <functional>
#include <set>
#include <string>

namespace updraft::legacy
{

// How a command of a setup script is run, and what is special about its arguments.
struct ScriptCommand
{
    std::function<std::string(const ScriptCall&)> run; // "" or why it failed
    std::set<int> raw = {};                            // arguments that are a variable's name or a label
    int command = -1;                                  // the one that is a command line (uds::OpSpec::commandArgs)
};

} // namespace updraft::legacy
