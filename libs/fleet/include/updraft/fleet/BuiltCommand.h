// +--------------------------------------------------------------------------------------------------+
// | File:        BuiltCommand.h                                                                      |
// | Description: A command built to be approved, or a plain sentence why it could not be.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Command.h"

namespace updraft::fleet
{

struct BuiltCommand
{
    std::optional<Command> command;
    std::string error; // plain sentence when command is empty
};

} // namespace updraft::fleet
