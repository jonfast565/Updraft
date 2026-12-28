// +--------------------------------------------------------------------------------------------------+
// | File:        AgentFixture.h                                                                      |
// | Description: Everything the suites of the agent include, with helpers that run an engine until   |
// |              it has nothing left to do.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/FakeGitHub.h"
#include "support/StaticHost.h"
#include "support/TestCatalogue.h"
#include "support/TestUtil.h"
#include "support/TextOps.h"
#include "support/Wait.h"
#include "updraft/agent/ReportFacts.h"
#include "updraft/base/Text.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/ipc/ServerCheck.h"
#include "updraft/uds/StateJournalSink.h"
#ifndef UPDRAFT_GUI_TEST_NETWORK
#include "support/TestNetwork.h"
#endif
#ifdef UPDRAFT_GUI_TEST_NETWORK
#include "../gui/support/GuiTestNetwork.h"
#endif

// (shared fixture) M4 exit criteria: publish v1 -> v2 on a fake GitHub, the agent upgrades; recall in the policy -> it
// downgrades to v1 from its package cache; plus the failure modes that matter (bad signatures, replayed policy, corrupt
// packages, failing health checks, crashes mid-install) and the IPC surface.

using namespace updraft;
using namespace updraft::agent;

namespace agenttest
{

// Asks for a check and runs the loop until the engine goes idle.
inline bool runUntilIdle(AgentEngine& e, int timeoutMs = 30000)
{
    bool idle = false;

    const auto onIdle = [&]
    {
        idle = true;
    };

    const int id = e.addIdleListener(onIdle);

    e.checkNow();

    const auto done = [&]
    {
        return idle;
    };

    (void)updraft::test::Wait::waitFor(done, timeoutMs);
    e.removeListener(id);
    return idle || !e.busy();
}

} // namespace agenttest

using namespace agenttest;
