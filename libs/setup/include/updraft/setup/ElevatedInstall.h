// +--------------------------------------------------------------------------------------------------+
// | File:        ElevatedInstall.h                                                                   |
// | Description: On Linux a window can't be opened with an administrator's rights: the wizard stays  |
// |              the person's, and this runs setup a second time, silently and with those rights,    |
// |              for what was chosen in it.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup/Export.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/uds/Host.h"
#include "updraft/uds/RunResult.h"

#include <string>
#include <vector>

namespace updraft::setup
{

// On Linux a window can't be opened with an administrator's rights: the wizard stays the person's, and this runs setup
// a second time, silently and with those rights, for what was chosen in it.
class UPDRAFT_SETUP_EXPORT ElevatedInstall
{
public:
    // Whether the wizard goes this way. Not with pages of the script's own or an activation: their answers would be
    // seen by everybody in the list of processes.
    static bool isNeeded(const SetupSession& session);
    static uds::RunResult run(const SetupSession& session, uds::Host* host);
    // The command line for what the session is to do; the package is checked against what the wizard saw.
    static std::vector<std::string> arguments(const SetupSession& session);
    static uds::RunResult resultOf(int exitCode, const std::string& output);
};

} // namespace updraft::setup
