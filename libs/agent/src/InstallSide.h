// +--------------------------------------------------------------------------------------------------+
// | File:        InstallSide.h                                                                       |
// | Description: The agent as the InstallDesk sees it.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/FleetSide.h"
#include "InstallGrants.h"
#include "InstallOrders.h"
#include "JobAftermath.h"
#include "software/ProductList.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent/PolicyDesk.h"
#include "updraft/agent/ReleaseDesk.h"
#include "updraft/agent/SoftwareDesk.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent/Voice.h"
#include "updraft/agent_install/InstallHost.h"
#include "updraft/agent_install/SelfUpdate.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/model/InstallPermit.h"

#include <memory>

namespace updraft::agent
{

// The agent as the InstallDesk sees it.
class InstallSide : public InstallHost
{
public:
    struct Around
    {
        Voice& voice;
        TrustKeeper& trust;
        SoftwareDesk& software;
        Chosen& chosen;
        InstallGrants& grants;
        InstallOrders& orders;
        PolicyDesk& policy;
        ReleaseSource& source;
        SelfUpdate& selfUpdate;
        FleetSide& fleet;
        JobAftermath& aftermath;
        const std::unique_ptr<ReleaseDesk>& releases;
    };

    explicit InstallSide(const Around& around)
        : m_around(around)
    {}

    const ProductConfig* productConfig(const std::string& product) const override
    {
        return m_around.software.products().find(product);
    }

    std::string platformFor(const std::string& product) const override
    {
        return m_around.software.products().platformFor(product);
    }

    std::string machineHash() const override { return m_around.trust.machineHash(); }

    base::TimePoint now() const override { return m_around.voice.now(); }

    const std::string& consoleLacks() const override { return m_around.software.products().consoleLacks(); }

    bool isInOwnPackage(const std::string& product) const override
    {
        return m_around.software.products().isInOwnPackage(product);
    }

    std::optional<ExternalResult> openPart(const std::string& product) const override
    {
        return m_around.software.products().openProgram(product);
    }

    bool chosen(const std::string& product) const override { return m_around.chosen.find(product) != nullptr; }

    std::string grantRefusal(const std::string& product, const Artifact& artifact, bool rollback) const override
    {
        return m_around.grants.refusal(product, artifact, rollback);
    }

    std::vector<std::string> servers(const std::string& product, const Artifact& artifact) const override
    {
        return InstallPermit::servers(m_around.grants.facts(product, artifact, false));
    }

    InstallGate::Result installGate(const std::string& product, const PendingRelease& release) const override
    {
        return m_around.releases->gate(product, release);
    }

    std::string installMode(const std::string& product) const override
    {
        return m_around.releases->installMode(product);
    }

    PolicyTarget target(const std::string& product) const override { return m_around.releases->target(product); }

    bool isTarget(const std::string& product, const std::string& version) const override
    {
        return m_around.releases->isTarget(product, version);
    }

    bool stillWanted(const InstallSpec& spec) const override { return m_around.orders.stillWanted(spec); }

    std::string verifyRelease(const std::string& bytes, const std::string& signature) const override
    {
        return m_around.trust.trust().verifyRelease(bytes, signature, m_around.trust.machineHash(),
                                                    m_around.voice.now());
    }

    void fetchTrust(std::function<void()> then) override { m_around.policy.fetchTrust(std::move(then)); }

    std::int64_t trustSerial() const override { return m_around.trust.trust().serial(); }

    ReleaseSource& source() override { return m_around.source; }

    SelfUpdate& selfUpdate() override { return m_around.selfUpdate; }

    void packageHere(const std::string& sha256, const std::string& path) override
    {
        m_around.fleet.nearby().offer(sha256, path);
    }

    void record(const std::string& level, const std::string& product, const std::string& message) override
    {
        m_around.voice.record(level, product, message);
    }

    void log(const std::string& level, const std::string& product, const std::string& message) override
    {
        m_around.voice.log(level, product, message);
    }

    void event(const std::string& name, const base::Json& params) override { m_around.voice.event(name, params); }

    void changed() override { m_around.voice.changed(); }

    void report(const InstallJob& job, const std::string& outcome, const std::string& error) override
    {
        m_around.fleet.state().jobEnded(job, outcome, error);
    }

    void queueRecord(const base::Json& record) override { m_around.fleet.link().queue(record); }

    void jobEnded(const Ended& end) override { m_around.aftermath.ended(end); }

    void jobHeld(const std::string& reason) override { m_around.aftermath.held(reason); }

    void handedOff(const std::string& product) override { m_around.aftermath.handedOff(product); }

    void removed(const Ended& end) override { m_around.aftermath.removed(end); }

    void dropTarget(const std::string& product) override { m_around.releases->drop(product); }

private:
    const Around m_around;
};

} // namespace updraft::agent
