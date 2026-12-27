// +--------------------------------------------------------------------------------------------------+
// | File:        TestEngine.h                                                                        |
// | Description: An agent engine on a test network of its own, with its log and record calls opened  |
// |              up to the tests.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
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

class TestEngine : private updraft::test::TestNetwork, public updraft::agent::AgentEngine
{
public:
    explicit TestEngine(updraft::agent::AgentConfig config)
        : TestNetwork(config),
          AgentEngine(std::move(config), updraft::agent::AgentIo
          {
              http(),
              scheduler(),
              {}
          })
    {}

    using AgentEngine::log;
    using AgentEngine::record;
};

} // namespace agenttest

using namespace agenttest;
