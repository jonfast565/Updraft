// +--------------------------------------------------------------------------------------------------+
// | File:        ServiceUnit.h                                                                       |
// | Description: Pure text generators for the OS service definitions (so they are unit-testable      |
// |              without touching the system).                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/ServiceSpec.h"
#include "updraft/base/AppPaths.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// Pure text generators for the OS service definitions (so they are unit-testable without touching the system).
class UPDRAFT_AGENT_EXPORT ServiceUnit
{
public:
    static std::string launchdLabel(Scope scope); // com.updraft.agent[.user]
    static std::string
    launchdPlist(const ServiceSpec& s);                   // LaunchDaemon / LaunchAgent; "" when a path cannot go in XML
    static std::string systemdUnit(const ServiceSpec& s); // Linux system or --user unit
    static constexpr const char* kHaikuJob = "x-vnd.updraft-agent";
    static std::string haikuJob(const ServiceSpec& s);              // for launch_daemon; "" when a path cannot go in
    static std::string windowsServiceCommand(const ServiceSpec& s); // binPath= for sc.exe create
    // Where the definition goes on this OS: /Library/LaunchDaemons, ~/Library/LaunchAgents, /etc/systemd/system,
    // ~/.config/systemd/user
    static std::string serviceFilePath(Scope scope, const std::string& home);
    // Commands updraft-swap uses to restart / stop the installed agent service on this OS (untested against a live
    // service manager). POSIX needs no stop: files can be replaced under a running process, and the restart replaces
    // it.
    static std::vector<std::string> defaultRestartCommand(Scope scope);
    static std::vector<std::string> stopCommand(Scope scope); // stopped, and not started again; {} = the file is all
    static std::vector<std::string> defaultStopCommand(Scope scope);

private:
    static std::string unitArg(const std::string& a);
};

} // namespace updraft::agent
