// +--------------------------------------------------------------------------------------------------+
// | File:        CommandOrder.h                                                                      |
// | Description: A command that has been checked and is to be obeyed now, and who approved it, as    |
// |              this machine verified that.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Command.h"

#include <string>

namespace updraft::agent
{

// A command that has been checked and is to be obeyed now, and who approved it, as this machine verified that. Anything
// that names a person uses `by`, never a name written in the command.
struct CommandOrder
{
    const fleet::Command& command;
    fleet::ApprovedBy by = {};
    std::string envelope = {}; // the signed command as it came
    bool mayWait = true;       // whether an install may wait for a newer catalogue
};

} // namespace updraft::agent
