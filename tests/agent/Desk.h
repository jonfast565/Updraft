// +--------------------------------------------------------------------------------------------------+
// | File:        Desk.h                                                                              |
// | Description: An agent with a made-up computer and two disks, asked over IPC as by someone        |
// |              sitting at the machine.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FakeComputer.h"
#include "Fixture.h"
#include "support/IpcSession.h"
#include "TestService.h"

struct Desk
{
    Fixture f;
    AgentConfig cfg;
    std::unique_ptr<TestService> svc;
    updraft::manage::Machine::Make machine;
    FakeComputer* computer = nullptr;
    std::unique_ptr<updraft::test::IpcSession> c;

    Desk()
    {
        REQUIRE(f.init());
        cfg = f.config();
        cfg.products.clear();
        cfg.portal.enabled = false;
    }

    void start(const BackgroundFact<updraft::DiskReport>::Collect& disks =
                   [](const auto&)
               {
                   return Desk::twoDisks();
               });

    static updraft::DiskReport twoDisks();

    updraft::base::Json health() { return c->callSync("health").result; }

    updraft::base::Json known();
};
