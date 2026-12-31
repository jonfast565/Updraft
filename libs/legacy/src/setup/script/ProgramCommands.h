// +--------------------------------------------------------------------------------------------------+
// | File:        ProgramCommands.h                                                                   |
// | Description: Programs that are started, and shortcuts to them.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CommandGroup.h"

#include <string>

namespace updraft::legacy
{

// Programs that are started, and shortcuts to them.
class ProgramCommands : public CommandGroup
{
public:
    using CommandGroup::CommandGroup;

    Commands commands() override;

private:
    std::string exec(const ScriptCall& c);
    std::string execWait(const ScriptCall& c);
    std::string shortcut(const ScriptCall& c);
    std::string start(const ScriptCall& c, bool wait, int* code);
    static bool hasControl(const Shortcut& shortcut);
};

} // namespace updraft::legacy
