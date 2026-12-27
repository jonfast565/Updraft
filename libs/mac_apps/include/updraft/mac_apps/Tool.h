// +--------------------------------------------------------------------------------------------------+
// | File:        Tool.h                                                                              |
// | Description: Runs one of the system's tools with nothing of the caller's environment that could  |
// |              change what it does.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Process.h"
#include "updraft/mac_apps/Export.h"

#include <string>
#include <vector>

namespace updraft::mac_apps
{

// Runs one of the system's tools with nothing of the caller's environment that could change what it does.
class UPDRAFT_MAC_APPS_EXPORT Tool
{
public:
    // How long it may take and what may stop it; the rest of the options are set here.
    static base::Process::Outcome ask(const std::string& program, const std::vector<std::string>& args,
                                      base::Process::Options limits = {});
    // "" when it worked, otherwise `failed` and what the tool said about it.
    static std::string run(const std::string& program, const std::vector<std::string>& args, const std::string& failed,
                           const base::Process::Options& limits = {});
};

} // namespace updraft::mac_apps
