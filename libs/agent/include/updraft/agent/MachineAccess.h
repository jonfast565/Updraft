// +--------------------------------------------------------------------------------------------------+
// | File:        MachineAccess.h                                                                     |
// | Description: What the agent touches of the machine it runs on.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Restarter.h"
#include "updraft/agent/SystemRunner.h"
#include "updraft/agent/WakeSender.h"
#include "updraft/agent_sessions/SessionAccess.h"
#include "updraft/agent_work/PackageRunner.h"
#include "updraft/discover_net/Seeker.h"
#include "updraft/machine_care/AccountKeeper.h"
#include "updraft/machine_facts/BackgroundFact.h"
#include "updraft/machine_facts/DiskCollector.h"
#include "updraft/machine_facts/PostureRunner.h"
#include "updraft/manage/Machine.h"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace updraft::agent
{

// What the agent touches of the machine it runs on. It is this machine unless a test puts another in its place, before
// the agent starts.
struct MachineAccess
{
    std::function<bool()> metered; // the network costs money; empty: never
    RelayConnector relay;          // empty: no live sessions
    manage::Machine::Make machine; // services and processes; empty: its own
    Restarter restarter;
    PostureRunner::Collect posture; // empty: its own
    BackgroundFact<DiskReport>::Collect disks = &DiskCollector::collect;
    AccountKeeper::Make accounts = &AccountSystem::host;
    bool mayChangeAccounts = PackageRunner::isRoot();
    SystemRunner::Make system; // its settings; empty: its own
    WakeSender::Destinations wakeTo = &WakeSender::broadcasts;
    discover::Seeker::Ask seek = &discover::Seeker::askAll; // who is on the local networks
    std::vector<std::string> packageTools;                  // folders; empty: where the system has them

    void useAccounts(AccountKeeper::Make make) // which may be changed, whoever the agent runs as
    {
        accounts = std::move(make);
        mayChangeAccounts = true;
    }
};

} // namespace updraft::agent
