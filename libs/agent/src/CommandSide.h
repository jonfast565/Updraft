// +--------------------------------------------------------------------------------------------------+
// | File:        CommandSide.h                                                                       |
// | Description: The class CommandSide                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/CommandInbox.h"
#include "InstallOrders.h"
#include "software/ProductList.h"
#include "software/SoftwareChoices.h"
#include "updraft/agent/AgentEngine.h"
#include "updraft/agent/CommandHost.h"
#include "updraft/agent/SoftwareDesk.h"
#include "updraft/agent/SoftwarePortal.h"
#include "updraft/agent_install/InstallDesk.h"

namespace updraft::agent
{

class AgentEngine::CommandSide : public CommandHost
{
public:
    explicit CommandSide(AgentEngine& engine)
        : m_engine(engine)
    {}

    void checkNow() override { m_engine.checkNow(); }

    void setPaused(bool paused) override { m_engine.setPaused(paused); }

    std::string deferralReason() const override { return m_engine.deferralReason(); }

    std::vector<std::string> productNames() const override { return m_engine.m_software->products().names(); }

    void acceptLicense(const std::string& product, const std::string& licence) override
    {
        m_engine.acceptLicense(product, licence);
    }

    bool install(const std::string& product, const std::string& version, const std::string& command) override
    {
        std::string err;

        return m_engine.m_orders->take(Chosen::By::Fleet, product, version, &err, command);
    }

    bool rollback(const std::string& product, const std::string& version, const std::string& command) override
    {
        std::string err;

        return m_engine.m_installs->rollback(product, version, command, &err);
    }

    std::string offerRefusal(const std::string& product) const override
    {
        return m_engine.m_software->choices().refusal(product);
    }

    bool installLater(const CommandOrder& order) override { return m_engine.m_inbox->later(order); }

    std::string uninstall(const std::string& product, const std::string& command, bool* later) override
    {
        return m_engine.portal().uninstall(product, command, later);
    }

private:
    AgentEngine& m_engine;
};

} // namespace updraft::agent
