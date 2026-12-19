#pragma once
#include "updraft/agent/Export.h"
#include "updraft/core/Paths.h"

#include <QString>

namespace updraft::agent {

// Pure text generators for the OS service definitions (so they are unit-testable without touching the system).
struct ServiceSpec {
    QString exePath;      // absolute path of updraftd
    QString configPath;   // absolute path of the agent config
    Scope scope = Scope::System;
    QString logPath;      // optional
};

UPDRAFT_AGENT_EXPORT QString launchdLabel(Scope scope);                         // com.updraft.agent[.user]
UPDRAFT_AGENT_EXPORT QString launchdPlist(const ServiceSpec &s);                // macOS LaunchDaemon / LaunchAgent; empty when a path cannot go in XML
UPDRAFT_AGENT_EXPORT QString systemdUnit(const ServiceSpec &s);                 // Linux system or --user unit
UPDRAFT_AGENT_EXPORT QString windowsServiceCommand(const ServiceSpec &s);       // binPath= for sc.exe create
// Where the definition goes on this OS: /Library/LaunchDaemons, ~/Library/LaunchAgents, /etc/systemd/system, ~/.config/systemd/user
UPDRAFT_AGENT_EXPORT QString serviceFilePath(Scope scope, const QString &home);
// Commands updraft-swap uses to restart / stop the installed agent service on this OS (untested against a live service
// manager). POSIX needs no stop: files can be replaced under a running process, and the restart replaces the process.
UPDRAFT_AGENT_EXPORT QStringList defaultRestartCommand(Scope scope);
UPDRAFT_AGENT_EXPORT QStringList defaultStopCommand(Scope scope);

} // namespace updraft::agent
