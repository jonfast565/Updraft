// +--------------------------------------------------------------------------------------------------+
// | File:        OpSpec.h                                                                            |
// | Description: Compile-time metadata for every command the compiler accepts.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_lang/Export.h"

#include <algorithm>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds
{

// Compile-time metadata for every command the compiler accepts. The runtime implementation
// lives in the interpreter (one function per entry; a test asserts the two stay in sync).
struct UPDRAFT_UDS_LANG_EXPORT OpSpec
{
    std::string name;
    int minArgs = 0;
    int maxArgs = 0; // positional args after flags are removed; -1 = unlimited
    std::map<std::string, int>
        flags;                // lower-case flag -> number of following value args (0 or 1); `/name=value` also accepted
    std::vector<int> outVars; // positions holding a variable name (not interpolated)
    std::vector<int> labels;  // positions holding a label (resolved to an instruction index)
    std::vector<std::string> platforms; // empty = all; else subset of windows/macos/linux
    bool mutating = true;               // skipped (and described) in --dry-run
    bool requiresSD = false;            // MessageBox: /SD is mandatory
    // Positions and flags that hold a command line: a variable's value in one never becomes more than one word of it
    // (Strings::interpolateCommand), unless the script says /words.
    std::vector<int> commandArgs = {};
    std::vector<std::string> commandFlags = {};

    bool isOutVar(int pos) const { return std::find(outVars.begin(), outVars.end(), pos) != outVars.end(); }

    bool isLabel(int pos) const { return std::find(labels.begin(), labels.end(), pos) != labels.end(); }

    bool isCommand(int pos) const
    {
        return std::find(commandArgs.begin(), commandArgs.end(), pos) != commandArgs.end();
    }

    bool isCommand(const std::string& flag) const
    {
        return std::find(commandFlags.begin(), commandFlags.end(), flag) != commandFlags.end();
    }

    bool runsOn(std::string_view os) const
    {
        return platforms.empty() || std::find(platforms.begin(), platforms.end(), os) != platforms.end();
    }
};

} // namespace updraft::uds
