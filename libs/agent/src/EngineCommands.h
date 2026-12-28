// +--------------------------------------------------------------------------------------------------+
// | File:        EngineCommands.h                                                                    |
// | Description: The engine as fleet commands see it.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/AgentEngine.h"
#include "updraft/agent/CommandTarget.h"

namespace updraft::agent
{

// The engine as fleet commands see it.
class EngineCommands : public CommandTarget
{
public:
    EngineCommands(AgentEngine& e, std::string envelope, bool mayWait = true)
        : m_e(e),
          m_envelope(std::move(envelope)),
          m_mayWait(mayWait)
    {}

    void checkNow() override { m_e.checkNow(); }

    void setPaused(bool paused) override { m_e.setPaused(paused); }

    std::string deferralReason() const override { return m_e.deferralReason(); }

    std::vector<std::string> productNames() const override { return m_e.productNames(); }

    void acceptLicense(const std::string& product, const std::string& licence) override
    {
        m_e.acceptLicense(product, licence);
    }

    bool install(const std::string& product, const std::string& version) override
    {
        const auto installNow = [&](std::string* e)
        {
            return m_e.install(product, version, e);
        };

        return asCommand(installNow);
    }

    bool rollback(const std::string& product, const std::string& version) override
    {
        const auto rollbackNow = [&](std::string* e)
        {
            return m_e.rollback(product, version, e);
        };

        return asCommand(rollbackNow);
    }

    std::string offerRefusal(const std::string& product) const override { return m_e.offerRefusal(product); }

    bool installLater(const fleet::Command& c) override { return m_mayWait && m_e.installLater(c); }

    JobAnswer uninstall(const fleet::Command& c) override;

    void beginSigned(const fleet::ApprovedBy& by) override { m_e.setCommandApprovedBy(by); }

    void beginCommand(const std::string& id) override { m_id = id; }

    std::string scriptRefusal(const fleet::Script& s) const override { return m_e.scriptRefusal(s); }

    bool startScript(const fleet::Command& c) override { return m_e.startScript(c); }

    std::string fetchRefusal(const fleet::Fetch& f) const override { return m_e.fetchRefusal(f); }

    bool startFetch(const fleet::Command& c) override { return m_e.startFetch(c); }

    bool fetchWaits(const std::string& id) const override { return m_e.fetchWaits(id); }

    std::string netbootRefusal(const fleet::Netboot& n) const override { return m_e.netbootRefusal(n); }

    bool startNetboot(const fleet::Command& c) override { return m_e.startNetboot(c); }

    std::string packagesRefusal(const fleet::Packages& p) const override { return m_e.packagesRefusal(p); }

    bool startPackages(const fleet::Command& c) override { return m_e.startPackages(c); }

    bool packagesWait(const std::string& id) const override { return m_e.packagesWait(id); }

    std::string vmsRefusal(const fleet::Vms& v) const override { return m_e.vmsRefusal(v); }

    bool startVms(const fleet::Command& c) override { return m_e.startVms(c); }

    JobAnswer controlJob(const fleet::Command& c) override
    {
        // the pause ends by itself with the command that asked for it (the engine caps it at kMaxPauseHours)
        const auto controlWork = m_e.controlWork(c.job.op, c.job.command, c.expires);

        return { controlWork.refusal, controlWork.pending };
    }

    std::string startDesk(const fleet::Command& c) override { return m_e.startDesk(c, m_envelope); }

    std::string startTerminal(const fleet::Command& c) override { return m_e.startTerminal(c); }

    std::string startManage(const fleet::Command& c) override { return m_e.startManage(c); }

    std::string startRestart(const fleet::Command& c) override { return m_e.startRestart(c); }

    std::string startCollect(const fleet::Command& c) override { return m_e.startCollect(c); }

    std::string sendWake(const fleet::Command& c) override { return m_e.sendWake(c); }

    std::string scheduleScript(const fleet::Command& c) override { return m_e.scheduleScript(c); }

    std::string takeMessage(const fleet::Command& c) override { return m_e.takeMessage(c); }

    std::string changeAccount(const fleet::Command& c) override { return m_e.changeAccount(c); }

private:
    // The job it queues streams its install log under the command's id.
    template <class F>
    bool asCommand(F f)
    {
        m_e.setCommandLogId(m_id);

        std::string err;
        const bool ok = f(&err);

        m_e.setCommandLogId({});
        return ok;
    }

    AgentEngine& m_e;
    std::string m_envelope; // the signed command as it came
    bool m_mayWait;         // whether an install may wait for a newer catalogue
    std::string m_id;
};

} // namespace updraft::agent
