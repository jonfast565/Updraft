#pragma once
#include "updraft/agent/Export.h"
#include "updraft/fleet/Command.h"

#include <string>
#include <vector>

namespace updraft::agent {

// What a fleet command may ask of the agent: the engine's own public operations, so every normal safeguard stays.
class UPDRAFT_AGENT_EXPORT CommandTarget {
public:
    virtual ~CommandTarget() = default;
    virtual void checkNow() = 0;
    virtual void setPaused(bool paused) = 0;
    virtual std::string deferralReason() const = 0;           // "" = automatic work may run now
    virtual std::vector<std::string> productNames() const = 0;
    virtual void acceptLicense(const std::string &product, const std::string &licence) = 0;
    virtual bool install(const std::string &product, const std::string &version) = 0;
    virtual bool rollback(const std::string &product, const std::string &version) = 0;
};

// Runs a command that has already been verified (signature, expiry, replay, target). Commands use the target's normal
// operations: signed policy and manifests, health check and automatic rollback, downgrade rules. A command cannot
// install anything the policy would refuse.
class UPDRAFT_AGENT_EXPORT CommandExecutor {
public:
    struct Result {
        std::string outcome;   // applied | refused | failed
        std::string code;      // short, no paths or messages: "held", "no-product", "install", "rollback", ""
    };
    explicit CommandExecutor(CommandTarget &target) : m_target(target) {}
    Result run(const fleet::Command &c);

private:
    Result runInstall(const fleet::Command &c);
    Result runRollback(const fleet::Command &c);
    static Result applied() { return {"applied", {}}; }
    CommandTarget &m_target;
};

} // namespace updraft::agent
