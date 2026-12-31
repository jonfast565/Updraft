// +--------------------------------------------------------------------------------------------------+
// | File:        InstallOrders.h                                                                     |
// | Description: What a person or the fleet asks to install: whether it can be, and as what it goes  |
// |              into the queue.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Chosen.h"
#include "updraft/agent_install/InstallSpec.h"

#include <memory>
#include <string>

namespace updraft
{

class StateDb;

}

namespace updraft::agent
{

struct AgentConfig;
class InstallDesk;
class PolicyDesk;
class ProductList;
class ReleaseDesk;
class SoftwareChoices;

// What a person or the fleet asks to install: whether it can be, and as what it goes into the queue.
class InstallOrders
{
public:
    struct Around
    {
        const AgentConfig& config;
        StateDb& db;
        const ProductList& products;
        SoftwareChoices& choices;
        const std::unique_ptr<InstallDesk>& installs;
        const std::unique_ptr<PolicyDesk>& policy;
        const std::unique_ptr<ReleaseDesk>& releases;
    };

    explicit InstallOrders(const Around& around)
        : m_config(around.config),
          m_db(around.db),
          m_products(around.products),
          m_choices(around.choices),
          m_installs(around.installs),
          m_policy(around.policy),
          m_releases(around.releases)
    {}

    bool take(Chosen::By by, const std::string& product, const std::string& version, std::string* err,
              const std::string& command = {});
    bool stillWanted(const InstallSpec& spec) const; // when its turn comes
    void rememberFailures();                         // at the start

private:
    const AgentConfig& m_config;
    StateDb& m_db;
    const ProductList& m_products;
    SoftwareChoices& m_choices;
    const std::unique_ptr<InstallDesk>& m_installs;
    const std::unique_ptr<PolicyDesk>& m_policy;
    const std::unique_ptr<ReleaseDesk>& m_releases;
};

} // namespace updraft::agent
