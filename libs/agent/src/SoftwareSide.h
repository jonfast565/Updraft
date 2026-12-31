// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareSide.h                                                                      |
// | Description: The class SoftwareSide                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/FleetLink.h"
#include "InstallOrders.h"
#include "software/SoftwareHost.h"
#include "updraft/agent/AgentEngine.h"

namespace updraft::agent
{

class AgentEngine::SoftwareSide : public SoftwareHost
{
public:
    explicit SoftwareSide(AgentEngine& engine)
        : m_engine(engine)
    {}

    bool paused() const override { return m_engine.m_paused; }

    std::string deferralReason() const override { return m_engine.deferralReason(); }

    bool busy() const override { return m_engine.busy(); }

    bool install(Chosen::By by, const std::string& product, const std::string& version, std::string* err) override
    {
        return m_engine.m_orders->take(by, product, version, err);
    }

    bool enqueue(const InstallSpec& spec, std::string* err) override { return m_engine.enqueue(spec, err); }

    std::string machine() const override { return m_engine.machineHash(); }

    void send(const base::Json& record) override { m_engine.m_link->queue(record); }

private:
    AgentEngine& m_engine;
};

} // namespace updraft::agent
