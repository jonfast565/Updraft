// +--------------------------------------------------------------------------------------------------+
// | File:        InstallSide.h                                                                       |
// | Description: The agent as the InstallDesk sees it.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "InstallOrders.h"
#include "updraft/agent/AgentEngine.h"
#include "updraft/agent_install/InstallHost.h"
#include "updraft/model/InstallPermit.h"

namespace updraft::agent
{

// The agent as the InstallDesk sees it.
class AgentEngine::InstallSide : public InstallHost
{
public:
    explicit InstallSide(AgentEngine& engine)
        : m_engine(engine)
    {}

    const ProductConfig* productConfig(const std::string& product) const override
    {
        return m_engine.m_software->products().find(product);
    }

    std::string platformFor(const std::string& product) const override
    {
        return m_engine.m_software->products().platformFor(product);
    }

    std::string machineHash() const override { return m_engine.machineHash(); }

    base::TimePoint now() const override { return m_engine.m_voice.now(); }

    const std::string& consoleLacks() const override { return m_engine.m_software->products().consoleLacks(); }

    bool isInOwnPackage(const std::string& product) const override
    {
        return m_engine.m_software->products().isInOwnPackage(product);
    }

    std::optional<ExternalResult> openPart(const std::string& product) const override
    {
        return m_engine.m_software->products().openProgram(product);
    }

    bool chosen(const std::string& product) const override { return m_engine.m_chosen->find(product) != nullptr; }

    std::string grantRefusal(const std::string& product, const Artifact& artifact, bool rollback) const override
    {
        return m_engine.m_grants->refusal(product, artifact, rollback);
    }

    std::vector<std::string> servers(const std::string& product, const Artifact& artifact) const override
    {
        return InstallPermit::servers(m_engine.m_grants->facts(product, artifact, false));
    }

    InstallGate::Result installGate(const std::string& product, const PendingRelease& release) const override
    {
        return m_engine.m_releases->gate(product, release);
    }

    std::string installMode(const std::string& product) const override
    {
        return m_engine.m_releases->installMode(product);
    }

    PolicyTarget target(const std::string& product) const override { return m_engine.m_releases->target(product); }

    bool isTarget(const std::string& product, const std::string& version) const override
    {
        return m_engine.m_releases->isTarget(product, version);
    }

    bool stillWanted(const InstallSpec& spec) const override { return m_engine.m_orders->stillWanted(spec); }

    std::string verifyRelease(const std::string& bytes, const std::string& signature) const override
    {
        return m_engine.m_trust->trust().verifyRelease(bytes, signature, m_engine.machineHash(),
                                                       m_engine.m_voice.now());
    }

    void fetchTrust(std::function<void()> then) override { m_engine.m_policy->fetchTrust(std::move(then)); }

    std::int64_t trustSerial() const override { return m_engine.m_trust->trust().serial(); }

    ReleaseSource& source() override { return *m_engine.m_source; }

    SelfUpdate& selfUpdate() override { return *m_engine.m_selfUpdate; }

    void packageHere(const std::string& sha256, const std::string& path) override
    {
        m_engine.m_nearby->offer(sha256, path);
    }

    void record(const std::string& level, const std::string& product, const std::string& message) override
    {
        m_engine.record(level, product, message);
    }

    void log(const std::string& level, const std::string& product, const std::string& message) override
    {
        m_engine.log(level, product, message);
    }

    void event(const std::string& name, const base::Json& params) override { m_engine.emitEvent(name, params); }

    void changed() override { m_engine.m_voice.changed(); }

    void report(const InstallJob& job, const std::string& outcome, const std::string& error) override
    {
        m_engine.m_state->jobEnded(job, outcome, error);
    }

    void queueRecord(const base::Json& record) override { m_engine.m_link->queue(record); }

    void jobEnded(const Ended& end) override { m_engine.onJobEnded(end); }

    void jobHeld(const std::string& reason) override { m_engine.onJobHeld(reason); }

    void handedOff(const std::string& product) override { m_engine.onHandedOff(product); }

    void removed(const Ended& end) override { m_engine.onRemoved(end); }

    void dropTarget(const std::string& product) override { m_engine.m_releases->drop(product); }

private:
    AgentEngine& m_engine;
};

} // namespace updraft::agent
