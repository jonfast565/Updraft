// +--------------------------------------------------------------------------------------------------+
// | File:        SystemCommands.h                                                                    |
// | Description: What a script asks of the computer.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CommandGroup.h"

#include <string>

namespace updraft::legacy
{

// What a script asks of the computer.
class SystemCommands : public CommandGroup
{
public:
    using CommandGroup::CommandGroup;

    Commands commands() override;

private:
    std::string readEnv(const ScriptCall& c);
    std::string rebootRequired(const ScriptCall& c);
    std::string diskSpace(const ScriptCall& c);
    std::string osVersion(const ScriptCall& c);
    std::string isAdmin(const ScriptCall& c);
};

} // namespace updraft::legacy
