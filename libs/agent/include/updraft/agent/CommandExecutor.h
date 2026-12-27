// +--------------------------------------------------------------------------------------------------+
// | File:        CommandExecutor.h                                                                   |
// | Description: Runs a command that has already been verified (signature, expiry, replay, target).  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandTarget.h"
#include "updraft/agent/Export.h"
#include "updraft/fleet/VerifiedCommand.h"

#include <string>

namespace updraft::agent
{

// Runs a command that has already been verified (signature, expiry, replay, target). Commands use the target's normal
// operations: signed policy and manifests, health check and automatic rollback, downgrade rules. A command cannot
// install anything the policy would refuse.
class UPDRAFT_AGENT_EXPORT CommandExecutor
{
public:
    struct Result
    {
        std::string outcome; // applied | refused | failed
        std::string code;    // short, no paths or messages: "held", "no-product", "install", "rollback", ""
    };

    explicit CommandExecutor(CommandTarget& target)
        : m_target(target)
    {}

    Result run(const fleet::Command& c);
    Result run(const fleet::VerifiedCommand& v); // tells the target who signed it first

private:
    Result runInstall(const fleet::Command& c);
    Result runRollback(const fleet::Command& c);
    Result runUninstall(const fleet::Command& c);
    Result runScript(const fleet::Command& c);
    Result runFetch(const fleet::Command& c);
    Result runNetboot(const fleet::Command& c);
    Result runPackages(const fleet::Command& c);
    Result runVms(const fleet::Command& c);
    Result runJob(const fleet::Command& c);
    Result runDesk(const fleet::Command& c);
    Result runTerminal(const fleet::Command& c);
    Result runManage(const fleet::Command& c);
    Result runRestart(const fleet::Command& c);
    Result runCollect(const fleet::Command& c);
    Result runWake(const fleet::Command& c);
    Result runMessage(const fleet::Command& c);
    Result runAccount(const fleet::Command& c);

    static Result applied() { return { "applied", {} }; }

    CommandTarget& m_target;
};

} // namespace updraft::agent
