// "Set up a fleet" in the console's window, with the real server program: from nothing to a signed-in admin. The keys
// are only in this process and its scratch folder. UPDRAFT_SCREENSHOTS=<dir> saves the pages in light and dark mode.
#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "NewFleetQuickWorld.h"
#include "support/ThisComputer.h"
#include "updraft/base/Fs.h"
#include "updraft/people_ui/NewFleetDesk.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using fleet_setup::NewFleet;
using test::QuickLook;

namespace
{

struct TstNewFleetQuick
{
    void fromNothingToAFleet()
    {
        NewFleetQuickWorld world;

        UPDRAFT_TRY(world.item("emptySecond"), 5000);
        world.look("new-fleet-0-signed-out");
        world.click("emptySecond");
        UPDRAFT_TRY(world.item("newFleetSheet") || world.item("fleetNameField"), 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.type("newUser", "fleet-server");
        UPDRAFT_COMPARE(world.desk()->userProblem(), QString("The server has that name."));
        world.fillIn();
        world.look("new-fleet-1-form");
        world.click("yes");

        UPDRAFT_TRY(world.item("copyRoot"), 30000);
        world.look("new-fleet-2-ready");
        REQUIRE((world.client.connected() && world.made->desk()->admin()));
        UPDRAFT_COMPARE(world.desk()->address(), QString("http://127.0.0.1:%1").arg(world.port));
        REQUIRE((keys::KeyRing::shared().approver() && keys::KnownFleet::shared().root()));
        world.picked = world.dir.filePath("root.key");
        world.click("copyRoot");
        UPDRAFT_COMPARE(world.desk()->copyProblem(), QString());
        REQUIRE(base::Fs::existsAny(world.picked.toStdString()));
        world.look("new-fleet-3-copied");
        world.click("addFactor"); // recommended, and back here afterwards
        world.secondFactor();
        UPDRAFT_TRY(world.item("copyRoot") && !world.item("addFactor"), 10000);
        REQUIRE(world.item("copyRoot"));
        world.click("firstMachine");
        UPDRAFT_TRY(!world.item("copyRoot"), 5000);
        world.look("new-fleet-4-first-machine");
    }

    void whatFailsLeavesNothingAndSaysWhy()
    {
        NewFleetQuickWorld world;
        world.server->refuses = "launchd did not take it.";

        world.click("emptySecond");
        world.fillIn();
        world.click("yes");
        UPDRAFT_TRY_COMPARE(world.desk()->problem(), QString("launchd did not take it."), 30000);
        REQUIRE((world.desk()->step() == NewFleetDesk::Form && !base::Fs::existsAny(world.folder())));
        REQUIRE((!keys::KeyRing::shared().approver() && !keys::KnownFleet::shared().root()));
        world.look("new-fleet-5-failed");
        world.server->refuses.clear(); // and it can be tried again at once
        world.click("yes");
        UPDRAFT_TRY(world.item("copyRoot"), 30000);
    }

    void anotherFleetIsGivenUpKnowingly()
    {
        NewFleetQuickWorld world;
        test::TestFleet old;

        test::ThisComputer::know(old);

        const auto make = [&world]
        {
            return std::make_unique<NewFleet>(NewFleet::Place
            {
                FLEET_SERVER_EXE,
                world.folder(),
                world.server,
                base::PasswordHash::cheapest(),
                world.port
            },
                                              keys::KeyRing::shared(), keys::KnownFleet::shared());
        };

        world.desk()->setMake(make);
        world.click("emptySecond");
        world.fillIn();
        REQUIRE((world.item("replacesWarning") && !QuickLook::enabled(world.w(), "yes")));
        world.look("new-fleet-6-replaces");
        world.click("replaceIt");
        REQUIRE(QuickLook::enabled(world.w(), "yes"));
        world.click("openToOthers"); // then it takes an address
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.type("newHostField", "https://fleet.example.com");
        REQUIRE(!world.desk()->hostProblem().isEmpty());
        world.type("newHostField", "fleet.example.com");
        REQUIRE(QuickLook::enabled(world.w(), "yes")); // the server makes a certificate itself
        world.look("new-fleet-7-others");
    }
};

}
UPDRAFT_CASE(TstNewFleetQuick, fromNothingToAFleet)
UPDRAFT_CASE(TstNewFleetQuick, whatFailsLeavesNothingAndSaysWhy)
UPDRAFT_CASE(TstNewFleetQuick, anotherFleetIsGivenUpKnowingly)
