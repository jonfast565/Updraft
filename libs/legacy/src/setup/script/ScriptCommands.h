// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptCommands.h                                                                    |
// | Description: All commands a setup script can use here, by their names in uds.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FileCommands.h"
#include "FlowCommands.h"
#include "ProgramCommands.h"
#include "RegistryCommands.h"
#include "SystemCommands.h"
#include "TextCommands.h"

#include <string>

namespace updraft::legacy
{

// All commands a setup script can use here, by their names in uds.
class ScriptCommands
{
public:
    explicit ScriptCommands(const CommandGroup::Tools& tools);
    ScriptCommands(const ScriptCommands&) = delete;
    ScriptCommands& operator=(const ScriptCommands&) = delete;

    const ScriptCommand* find(const std::string& name) const; // null for one this client does not have

private:
    FlowCommands m_flow;
    FileCommands m_file;
    TextCommands m_text;
    RegistryCommands m_registry;
    ProgramCommands m_program;
    SystemCommands m_system;
    CommandGroup::Commands m_all;
};

} // namespace updraft::legacy
