// +--------------------------------------------------------------------------------------------------+
// | File:        InstallHost.h                                                                       |
// | Description: What the InstallDesk asks the agent, and what it tells it.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_install/InstallJob.h"
#include "updraft/agent_install/InstallSpec.h"
#include "updraft/agent_install/PendingRelease.h"
#include "updraft/agent_install/SelfUpdate.h"
#include "updraft/agent_run/ExternalResult.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/model/Artifact.h"
#include "updraft/model/InstallGate.h"
#include "updraft/model/PolicyTarget.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent
{

// What the InstallDesk asks the agent, and what it tells it. The desk does the work of one job after the other; what
// this machine should have, whose word counts and who hears of it is the agent's.
class InstallHost
{
public:
    struct Ended
    {
        InstallSpec spec;
        int job = 0;
        bool ok = false;
        std::string state;
    };

    virtual ~InstallHost() = default;

    virtual const ProductConfig* productConfig(const std::string& product) const = 0;
    virtual std::string platformFor(const std::string& product) const = 0; // which artifact is this machine's
    virtual std::string machineHash() const = 0;
    virtual base::TimePoint now() const = 0;
    virtual const std::string& consoleLacks() const = 0; // why Updraft Fleet can't be on this computer
    virtual bool isInOwnPackage(const std::string& product) const = 0;
    virtual std::optional<ExternalResult> openPart(const std::string& product) const = 0; // has to be closed first
    virtual bool chosen(const std::string& product) const = 0;                            // from the catalogue
    virtual std::string grantRefusal(const std::string& product, const Artifact& artifact, bool rollback) const = 0;
    virtual std::vector<std::string> servers(const std::string& product, const Artifact& artifact) const = 0;

    // What the policy wants.
    virtual InstallGate::Result installGate(const std::string& product, const PendingRelease& release) const = 0;
    virtual std::string installMode(const std::string& product) const = 0; // auto | ask | ...
    virtual PolicyTarget target(const std::string& product) const = 0;
    virtual bool isTarget(const std::string& product, const std::string& version) const = 0;
    virtual bool stillWanted(const InstallSpec& spec) const = 0;

    // Whose signature counts: "" or why this one does not.
    virtual std::string verifyRelease(const std::string& bytes, const std::string& signature) const = 0;
    virtual void fetchTrust(std::function<void()> then) = 0;
    virtual std::int64_t trustSerial() const = 0;

    virtual ReleaseSource& source() = 0;
    virtual SelfUpdate& selfUpdate() = 0;
    virtual void packageHere(const std::string& sha256, const std::string& path) = 0; // others nearby may have it

    // record: always kept in the history. log: from the owner's log level up.
    virtual void record(const std::string& level, const std::string& product, const std::string& message) = 0;
    virtual void log(const std::string& level, const std::string& product, const std::string& message) = 0;
    virtual void event(const std::string& name, const base::Json& params) = 0;
    virtual void changed() = 0; // the event with the whole state
    virtual void report(const InstallJob& job, const std::string& outcome, const std::string& error) = 0;
    virtual void queueRecord(const base::Json& record) = 0;

    // The job is gone when one of these comes; the agent looks at what follows from it and calls pump().
    virtual void jobEnded(const Ended& end) = 0;
    virtual void jobHeld(const std::string& reason) = 0;    // downloaded and verified, to be installed later
    virtual void handedOff(const std::string& product) = 0; // to updraft-swap: this process has to end
    virtual void removed(const Ended& end) = 0;
    virtual void dropTarget(const std::string& product) = 0; // it is being removed: the policy's answer is void
};

} // namespace updraft::agent
