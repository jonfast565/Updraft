// +--------------------------------------------------------------------------------------------------+
// | File:        TextCommands.h                                                                      |
// | Description: What is in a file: plain text, INI and JSON.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CommandGroup.h"

#include <string>

namespace updraft::legacy
{

// What is in a file: plain text, INI and JSON.
class TextCommands : public CommandGroup
{
public:
    using CommandGroup::CommandGroup;

    Commands commands() override;

private:
    std::string fileWrite(const ScriptCall& c);
    std::string fileReplace(const ScriptCall& c);
    std::string writeIni(const ScriptCall& c);
    std::string readIni(const ScriptCall& c);
    std::string deleteIni(const ScriptCall& c);
    std::string jsonSet(const ScriptCall& c);
    std::string jsonGet(const ScriptCall& c);
};

} // namespace updraft::legacy
