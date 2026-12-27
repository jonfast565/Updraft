// +--------------------------------------------------------------------------------------------------+
// | File:        SystemCommand.h                                                                     |
// | Description: Command lines run on the system (sc.exe, systemctl, launchctl, lsregister,          |
// |              update-mime-database ...).                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/uds/SystemRules.h"

#include <string>
#include <vector>

namespace updraft::uds
{

// Command lines run on the system (sc.exe, systemctl, launchctl, lsregister, update-mime-database ...).
class SystemCommand
{
public:
    // Runs to completion (one minute at most); false with *err (the command and what it printed) on failure.
    static bool run(const std::string& program, const std::vector<std::string>& args, std::string* err);
    // Undo action {k:"os_cmd", cmds:[[program,args...],...]}: runs each command; failures are reported but do not stop
    // the rest.
    static base::Json undo(const SystemRules::Commands& cmds);
    static std::string applyUndo(const base::Json& action);
    // Undo action {k:"service_remove", root, name}: deletes a Windows service (its registry key in a sandbox).
    static std::string applyServiceRemove(const base::Json& action);
};

} // namespace updraft::uds
