#pragma once
#include "updraft/agent/AgentEngine.h"
#include "updraft/fleet/Command.h"

namespace updraft::agent {

// Runs a command that has already been verified (signature, expiry, replay, target) against the engine. Commands use the
// engine's own public operations, so every normal safeguard stays: signed policy and manifests, health check and automatic
// rollback, downgrade rules. A command cannot install anything the policy would refuse.
class UPDRAFT_AGENT_EXPORT CommandExecutor {
public:
    struct Result {
        QString outcome;   // applied | refused | failed
        QString code;      // short, no paths or messages: "held", "no-product", "install", "rollback", ""
    };
    explicit CommandExecutor(AgentEngine &engine) : m_engine(engine) {}
    Result run(const fleet::Command &c);

private:
    Result runInstall(const fleet::Command &c);
    Result runRollback(const fleet::Command &c);
    static Result applied() { return {QStringLiteral("applied"), {}}; }
    AgentEngine &m_engine;
};

} // namespace updraft::agent
