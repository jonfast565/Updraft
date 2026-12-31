// +--------------------------------------------------------------------------------------------------+
// | File:        StateOpening.h                                                                      |
// | Description: The first thing an agent does when it starts: opens what it knows from before,      |
// |              finds out which machine this is and whose signatures it goes by.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../fleet/FleetLink.h"
#include "StartRepair.h"
#include "updraft/agent/Catalogue.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent/HomeUpdates.h"
#include "updraft/agent/PolicyDesk.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent/Voice.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/state/StateDb.h"

#include <string>

namespace updraft::agent
{

// The first thing an agent does when it starts: opens what it knows from before, finds out which machine this is and
// whose signatures it goes by. Without all of that it doesn't start.
class StateOpening
{
public:
    struct Around
    {
        AgentConfig& config; // which machine this is, when nobody said so
        StateDb& db;
        Voice& voice;
        FleetLink& link;
        HomeUpdates& home;
        TrustKeeper& trust;
        PolicyDesk& policy;
        Catalogue& catalogue;
        Chosen& chosen;
        StartRepair& repair;
    };

    explicit StateOpening(const Around& around)
        : m_around(around)
    {}

    bool open(std::string* err);

private:
    // steps of open(), in this order
    void nameMachine();
    bool openDatabase(std::string* err);
    void checkIdentity();
    bool restoreAccepted(std::string* err);

    static bool refused(std::string* err, const std::string& why); // always false, for the caller to return

    const Around m_around;
};

} // namespace updraft::agent
