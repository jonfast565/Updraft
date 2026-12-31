// +--------------------------------------------------------------------------------------------------+
// | File:        FlowCommands.h                                                                      |
// | Description: Values of variables, and where a script goes on.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CommandGroup.h"

#include <string>

namespace updraft::legacy
{

// Values of variables, and where a script goes on.
class FlowCommands : public CommandGroup
{
public:
    using CommandGroup::CommandGroup;

    Commands commands() override;

private:
    std::string strCpy(const ScriptCall& c);
    std::string strCmp(const ScriptCall& c);
    std::string intOp(const ScriptCall& c);
    std::string nothing(const ScriptCall& c);
    std::string messageBox(const ScriptCall& c);
    std::string ifFileExists(const ScriptCall& c);
    std::string sleep(const ScriptCall& c);
};

} // namespace updraft::legacy
