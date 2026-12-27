// +--------------------------------------------------------------------------------------------------+
// | File:        Prerequisites.h                                                                     |
// | Description: Checks a script's Requires against the machine and runs bundled installers for what |
// |              is missing.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// `Requires` at run time: what this machine has, and the bundled installers for what it lacks.
//
// Probes go through the SystemContext: on the real system they read the OS version, free space, the registry and
// program output; in a sandbox they read <sandbox>/sys/prereqs.json, so tests decide what the "machine" has:
//   {"os": {"version": "10.0.22631"}, "free_bytes": 123, "runtimes": {"vcredist-x64": "14.40"},
//    "commands": {"python3 --version": "Python 3.11.2"}, "installer_exit": {"vcredist-x64": 0}}
#include "Flow.h"
#include "Machine.h"
#include "updraft/uds/RequirementStatus.h"

namespace updraft::uds::internal
{

std::vector<RequirementStatus> evaluateRequirements(Machine& m);
// Before the first op: installs what can be installed (journaled as irreversible, like Exec), then fails the run if
// anything is still missing. In a dry run it only reports.
Flow ensureRequirements(Machine& m);

} // namespace updraft::uds::internal
