// +--------------------------------------------------------------------------------------------------+
// | File:        TestService.h                                                                       |
// | Description: An AgentEngine (or AgentService) on a network stack of its own, as the apps give    |
// |              them one (TestNetwork: curl on the suite's loop, or the Qt loop in a Qt suite); the |
// |              stack is built first and goes last.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/AgentService.h"
#include "updraft/agent/ServiceIo.h"
#ifndef UPDRAFT_GUI_TEST_NETWORK
#include "support/TestNetwork.h"
#endif
#ifdef UPDRAFT_GUI_TEST_NETWORK
#include "../gui/support/GuiTestNetwork.h"
#endif

using namespace updraft;
using namespace updraft::agent;

namespace agenttest
{

// An AgentEngine (or AgentService) on a network stack of its own, as the apps give them one (TestNetwork: curl on
// the suite's loop, or the Qt loop in a Qt suite); the stack is built first and goes last.
class TestService : private updraft::test::TestNetwork, public updraft::agent::AgentService
{
public:
    explicit TestService(updraft::agent::AgentConfig config, updraft::manage::Machine::Make machine = {})
        : TestNetwork(config),
          AgentService(std::move(config), updraft::agent::ServiceIo
          {
              reactor(),
              http(),
              {},
              {},
              std::move(machine)
          })
    {}
};

} // namespace agenttest

using namespace agenttest;
