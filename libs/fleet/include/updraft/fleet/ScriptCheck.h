// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptCheck.h                                                                       |
// | Description: A named assertion the agent checks after a script exits.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// A named assertion the agent checks after a script exits. It reports whether each one held; the console decides.
struct UPDRAFT_FLEET_EXPORT ScriptCheck
{
    enum class Kind
    {
        ExitCode,
        OutputContains,
        FileExists,
        Program
    };
    std::string name;
    Kind kind = Kind::ExitCode;
    std::string value; // ExitCode: the number; OutputContains: the text; FileExists / Program: an absolute path
    std::vector<std::string> args; // Program only
    // Whether it holds, by what the script did: a code counts only of a script that ended by itself. nullopt for a
    // program, which has to be run.
    std::optional<bool> holds(bool ended, std::int64_t exitCode, std::string_view output,
                              const std::function<bool(const std::string&)>& exists) const;
};

} // namespace updraft::fleet
