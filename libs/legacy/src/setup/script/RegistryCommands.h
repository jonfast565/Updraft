// +--------------------------------------------------------------------------------------------------+
// | File:        RegistryCommands.h                                                                  |
// | Description: The registry, and the entry in the list of programs.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CommandGroup.h"

#include <string>

namespace updraft::legacy
{

// The registry, and the entry in the list of programs.
class RegistryCommands : public CommandGroup
{
public:
    using CommandGroup::CommandGroup;

    Commands commands() override;

private:
    std::string writeText(const ScriptCall& c);
    std::string writeExpand(const ScriptCall& c);
    std::string writeDword(const ScriptCall& c);
    std::string writeQword(const ScriptCall& c);
    std::string readReg(const ScriptCall& c);
    std::string deleteValue(const ScriptCall& c);
    std::string deleteKey(const ScriptCall& c);
    std::string uninstallEntry(const ScriptCall& c);
    std::string number(const ScriptCall& c, std::uint64_t max, bool wide);
};

} // namespace updraft::legacy
