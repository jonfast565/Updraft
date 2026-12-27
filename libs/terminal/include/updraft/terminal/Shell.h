// +--------------------------------------------------------------------------------------------------+
// | File:        Shell.h                                                                             |
// | Description: Which shell a terminal gets: the owner's choice, else the login shell of the        |
// |              agent's account (Windows: PowerShell).                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Environment.h"
#include "updraft/terminal/Export.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::terminal
{

// Which shell a terminal gets: the owner's choice, else the login shell of the agent's account (Windows: PowerShell).
struct UPDRAFT_TERMINAL_EXPORT Shell
{
    std::string program;
    std::vector<std::string> args;
    std::string account; // whom it runs as
    std::string home;    // where it starts

    // `configured`: "" or an absolute path. nullopt when there is no shell to run.
    static std::optional<Shell> find(const std::string& configured, std::string* why);
    // `clean` with what a terminal needs added: TERM, a UTF-8 locale, and the account's HOME, USER and SHELL.
    base::Environment environment(base::Environment clean) const;
};

} // namespace updraft::terminal
