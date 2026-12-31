#include "Desk.h"

#include "FakeComputer.h"
#include "support/IpcSession.h"
#include "TestService.h"
#include "updraft/agent/PortalEndpoint.h"
#include "updraft/ipc/Client.h"

#ifdef _WIN32
#include <windows.h>
#include <sddl.h>
#endif

void Desk::start(const BackgroundFact<updraft::DiskReport>::Collect& disks)
{
    c.reset();
    svc.reset();
    svc = std::make_unique<TestService>(cfg, machine);
    svc->engine().machine().disks = disks;

    if (computer)
    {
        const auto make = [this](const auto&)
        {
            return std::make_unique<FakeComputer::System>(*computer);
        };

        svc->engine().machine().useAccounts(make);
    }

    std::string why;

    REQUIRE_MESSAGE(svc->start(&why), why);
    REQUIRE(svc->portalEndpoint());
    c = std::make_unique<updraft::test::IpcSession>(updraft::test::TestLoop::loop());
    REQUIRE_MESSAGE(c->connectTo(ipc::Client::portalName(cfg.ipcName)), c->error());
}

updraft::DiskReport Desk::twoDisks()
{
    updraft::DiskReport report;

    report.add("/", true, 100, 95);

    report.disks =
    {
        {
            "sda",
            "Fast disk",
            931,
            updraft::DiskReport::Health::Failing,
            {}
        }
    };

    return report;
}

updraft::base::Json Desk::known()
{
    updraft::base::Json json;

    const auto done = [&]
    {
        json = health();
        return json["at"].isString();
    };

    CHECK(updraft::test::Wait::waitFor(done, 20000));
    return json;
}
