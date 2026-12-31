// +--------------------------------------------------------------------------------------------------+
// | File:        CommandSide.h                                                                       |
// | Description: The agent as the handlers of its commands see it.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/CommandInbox.h"
#include "InstallGrants.h"
#include "InstallOrders.h"
#include "Rounds.h"
#include "software/ProductList.h"
#include "software/SoftwareChoices.h"
#include "updraft/agent/CommandHost.h"
#include "updraft/agent/SoftwareDesk.h"
#include "updraft/agent/SoftwarePortal.h"
#include "updraft/agent_install/InstallDesk.h"

#include <memory>

namespace updraft::agent
{

// The agent as the handlers of its commands see it.
class CommandSide : public CommandHost
{
public:
    struct Around
    {
        Rounds& rounds;
        SoftwareDesk& software;
        InstallGrants& grants;
        InstallOrders& orders;
        InstallDesk& installs;
        CommandInbox& inbox;
    };

    explicit CommandSide(const Around& around)
        : m_around(around)
    {}

    void checkNow() override { m_around.rounds.checkNow(); }

    void setPaused(bool paused) override { m_around.rounds.setPaused(paused); }

    std::string deferralReason() const override { return m_around.rounds.deferralReason(); }

    std::vector<std::string> productNames() const override { return m_around.software.products().names(); }

    void acceptLicense(const std::string& product, const std::string& licence) override
    {
        m_around.grants.accept(product, licence);
    }

    bool install(const std::string& product, const std::string& version, const std::string& command) override
    {
        std::string err;

        return m_around.orders.take(Chosen::By::Fleet, product, version, &err, command);
    }

    bool rollback(const std::string& product, const std::string& version, const std::string& command) override
    {
        std::string err;

        return m_around.installs.rollback(product, version, command, &err);
    }

    std::string offerRefusal(const std::string& product) const override
    {
        return m_around.software.choices().refusal(product);
    }

    bool installLater(const CommandOrder& order) override { return m_around.inbox.later(order); }

    std::string uninstall(const std::string& product, const std::string& command, bool* later) override
    {
        return m_around.software.portal().uninstall(product, command, later);
    }

private:
    const Around m_around;
};

} // namespace updraft::agent
