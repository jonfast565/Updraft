// +--------------------------------------------------------------------------------------------------+
// | File:        InstallSpec.h                                                                       |
// | Description: What an install, update, rollback or removal is asked to do: one entry of the       |
// |              InstallDesk's queue.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::agent
{

// What an install, update, rollback or removal is asked to do: one entry of the InstallDesk's queue.
struct InstallSpec
{
    std::string product;
    std::string version;
    std::string kind; // install | update | rollback | uninstall
    bool automatic = false;
    bool approved = false;    // ask mode: the user approved it (or the policy's grace period ran out)
    int forceAfterHours = -1; // from the policy's channel: how long it may wait for approval
    // "rollout" | "next": fetched ahead of time, it is not (yet) this machine's target: download, verify, hold
    std::string prestage;
    std::string logId;  // report.install_logs: the fleet command that asked for it ("" = a log id of its own)
    bool held = false;  // paused by a signed command while it waits: pump() passes over it
    std::string undoes; // goes back from this version, whose health check failed
};

} // namespace updraft::agent
