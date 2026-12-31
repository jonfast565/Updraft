// +--------------------------------------------------------------------------------------------------+
// | File:        MachineState.h                                                                      |
// | Description: What the fleet is told of this machine: its products, finished jobs, administrator  |
// |              rights given for a time, what its system can't do, and what it needs to know so     |
// |              that it sends the right commands.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_sessions/SessionAccess.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/Abilities.h"

#include <memory>
#include <string>

namespace updraft
{

class StateDb;

}

namespace updraft::agent
{

class AdminTerms;
class Catalogue;
class CentralSettings;
class CommandInbox;
class FleetLink;
class LiveSessions;
class PolicyDesk;
class ProductList;
class ReleaseDesk;
class SelfService;
class TrustKeeper;
struct InstallJob;

// What the fleet is told of this machine: its products, finished jobs, administrator rights given for a time, what its
// system can't do, and what it needs to know so that it sends the right commands.
class MachineState
{
public:
    struct Around
    {
        const AgentConfig& config;
        StateDb& db;
        FleetLink& link;
        TrustKeeper& trust;
        CentralSettings& settings;
        const RelayConnector& relay;
        const std::unique_ptr<CommandInbox>& inbox;
        const std::unique_ptr<Catalogue>& catalogue;
        const std::unique_ptr<PolicyDesk>& policy;
        const std::unique_ptr<ReleaseDesk>& releases;
        const std::unique_ptr<LiveSessions>& sessions;
        const std::unique_ptr<SelfService>& self;
        const std::unique_ptr<AdminTerms>& adminTerms;
    };

    MachineState(const Around& around, const ProductList& products)
        : m_context(around),
          m_products(products)
    {}

    void report();      // what this machine has and what it is about to do: when it changes, and at least daily
    void reportTerms(); // those there are or were lately; nothing on a machine that never had any
    void jobEnded(const InstallJob& job, const std::string& outcome, const std::string& error);

    base::Json::Object fields() const; // what this machine tells the server so it knows which commands to send
    fleet::Abilities lacks() const;    // what no command can do here

private:
    base::Json stateOf(const ProductConfig& product) const;

    const Around m_context;
    const ProductList& m_products;
};

} // namespace updraft::agent
