// +--------------------------------------------------------------------------------------------------+
// | File:        InstallSide.h                                                                       |
// | Description: The agent as the InstallDesk sees it.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/AgentEngine.h"
#include "updraft/agent_install/InstallHost.h"

namespace updraft::agent
{

// The agent as the InstallDesk sees it.
class AgentEngine::InstallSide : public InstallHost
{
public:
    explicit InstallSide(AgentEngine& engine)
        : m_engine(engine)
    {}

    const ProductConfig* productConfig(const std::string& product) const override;
    std::string platformFor(const std::string& product) const override;
    std::string machineHash() const override;
    base::TimePoint now() const override;
    const std::string& consoleLacks() const override;
    bool isInOwnPackage(const std::string& product) const override;
    std::optional<ExternalResult> openPart(const std::string& product) const override;
    bool chosen(const std::string& product) const override;
    std::string grantRefusal(const std::string& product, const Artifact& artifact, bool rollback) const override;
    std::vector<std::string> servers(const std::string& product, const Artifact& artifact) const override;
    InstallGate::Result installGate(const std::string& product, const PendingRelease& release) const override;
    std::string installMode(const std::string& product) const override;
    PolicyTarget target(const std::string& product) const override;
    bool isTarget(const std::string& product, const std::string& version) const override;
    bool stillWanted(const InstallSpec& spec) const override;
    std::string verifyRelease(const std::string& bytes, const std::string& signature) const override;
    void fetchTrust(std::function<void()> then) override;
    std::int64_t trustSerial() const override;
    ReleaseSource& source() override;
    SelfUpdate& selfUpdate() override;
    void packageHere(const std::string& sha256, const std::string& path) override;
    void record(const std::string& level, const std::string& product, const std::string& message) override;
    void log(const std::string& level, const std::string& product, const std::string& message) override;
    void event(const std::string& name, const base::Json& params) override;
    void changed() override;
    void report(const InstallJob& job, const std::string& outcome, const std::string& error) override;
    void queueRecord(const base::Json& record) override;
    void jobEnded(const Ended& end) override;
    void jobHeld(const std::string& reason) override;
    void handedOff(const std::string& product) override;
    void removed(const Ended& end) override;
    void dropTarget(const std::string& product) override;

private:
    AgentEngine& m_engine;
};

} // namespace updraft::agent
