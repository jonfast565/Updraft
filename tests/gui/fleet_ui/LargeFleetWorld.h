// +--------------------------------------------------------------------------------------------------+
// | File:        LargeFleetWorld.h                                                                   |
// | Description: The console against a stand-in server with a large fleet, counting requests and how |
// |              long the window is held up.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TestHttpServer.h"
#include "support/Wait.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_ui/FleetWindow.h"

#include <atomic>
#include <cstdio>

using namespace updraft;
using namespace updraft::fleet_ui;

struct LargeFleetWorld
{
    std::map<std::string, std::string> answers;
    std::map<std::string, int> asked; // by path without its query; under the server's lock
    std::atomic<int> requests = 0;
    std::atomic<int> details = 0;
    std::atomic<bool> down = false; // it answers, but with a problem
    test::TestHttpServer server;
    QtFleetClient client;
    ConsoleCore core{ &client };
    std::unique_ptr<FleetWindow> made;

    LargeFleetWorld();

    void answer(const std::shared_ptr<test::TestHttpServer::Connection>& c, const test::TestHttpServer::Request& r);

    ConsoleDesk* desk() const { return made->desk(); }

    MachinesDesk* machines() const { return desk()->machines(); }

    // Until nothing more is asked for.
    void rest() const
    {
        for (int before = -1; before != requests;)
        {
            before = requests;
            test::Wait::wait(400);
        }
    }

    // Converted lists while `what` runs, and how long it held the window up.
    int cost(const char* name, const std::function<void()>& what) const;
};
