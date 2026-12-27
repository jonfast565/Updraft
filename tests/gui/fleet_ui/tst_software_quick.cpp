// The Software page of the Qt Quick console, against a real in-process fleet server.
// UPDRAFT_SCREENSHOTS=<dir> saves it in light and dark mode.
#include "../support/FleetPeople.h"
#include "updraft/fleet_ui/RolloutPlans.h"
#include "updraft/fleet_ui/SendForms.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using test::FleetPeople;
using test::QuickLook;

namespace
{

struct World : FleetPeople
{
    SoftwareDesk* software() const { return desk()->software(); }

    void machine(int i, const std::string& products) const
    {
        report(R"({"type":"state","machine":"00000000000000)" + std::to_string(10 + i) +
               R"(","platform":"macos-arm64","agent":"1.2.0","products":[)" + products + "]}");
    }

    static std::string product(const std::string& name, const std::string& version, const std::string& more = {})
    {
        return R"({"product":")" + name + R"(","installed":")" + version +
               R"(","channel":"stable","install_mode":"auto")" + more + "}";
    }

    void fill() const
    {
        machine(0, product("acme-app", "2.1.0") + "," + product("viewer", "1.0.0"));
        machine(1, product("acme-app", "2.0.0"));
        machine(2, product("acme-app", "2.0.0", R"(,"delivery":"vendor")"));
        machine(3, product("acme-app", "1.9.0"));
    }

    void go()
    {
        desk()->setPlace(ConsoleDesk::Software);
        desk()->software()->setView(SoftwareDesk::Installed);
        client.refresh();
    }

    software_ui::SoftwareShelf::State state() const { return desk()->software()->shelf()->state(); }
};

} // namespace

class TstSoftwareQuick : public QObject
{
public:
    void productsAndTheirVersions()
    {
        World world;
        world.go();
        REQUIRE(QuickLook::item(world.w(), "state")); // not signed in: that, and nothing else
        world.enter("alice");
        UPDRAFT_TRY_COMPARE(int(world.state()), int(software_ui::SoftwareShelf::Empty), 10000);
        REQUIRE(QuickLook::item(world.w(), "softwareEmpty"));
        world.look("software-0-none");
        world.fill();
        world.go();
        UPDRAFT_TRY_COMPARE(world.software()->shelf()->rowCount(), 2, 10000);
        REQUIRE(!QuickLook::item(world.w(), "sendUpdate")); // nothing is chosen: the list has the room
        world.look("software-1-list");
        world.click("row-acme-app");
        UPDRAFT_COMPARE(world.software()->line(), QString("4 machines, 3 behind 2.1.0"));
        UPDRAFT_COMPARE(world.software()->vendor(), QString("Installed by the vendor's own installer on 1."));
        const auto& versions = world.software()->versions()->rows();
        UPDRAFT_COMPARE(int(versions.size()), 3);
        UPDRAFT_COMPARE(versions[0].value("version").toString(), QString("2.1.0")); // newest first
        UPDRAFT_COMPARE(versions[1].value("machines").toInt(), 2);
        UPDRAFT_COMPARE(versions[1].value("share").toDouble(), 0.5);
        world.look("software-1-behind");
        world.click("row-viewer");
        UPDRAFT_COMPARE(world.software()->line(), QString("1 machine, on 1.0.0"));
        world.client.refresh();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(world.software()->chosen(), QString("viewer")); // a refresh keeps what is chosen
        world.desk()->signOut();
        UPDRAFT_TRY_COMPARE(world.software()->shelf()->rowCount(), 0, 5000);
    }

    // The newest version for those behind; with nobody behind, for nobody yet.
    void anUpdateIsSentFromHere()
    {
        World world;
        world.fill();
        world.enter("oscar");
        world.go();
        UPDRAFT_TRY_COMPARE(world.software()->shelf()->rowCount(), 2, 10000);
        world.click("row-acme-app");
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "sendUpdate"), QString("Send to 3 behind…"));
        world.click("sendUpdate");
        UPDRAFT_TRY(QuickLook::item(world.w(), "action"), 5000);
        UPDRAFT_COMPARE(int(world.desk()->sending()->target()->target().machines.size()),
                        3); // named, and shown again before anything is signed
        const auto* form = qobject_cast<ActionForm*>(world.desk()->sending()->form());
        REQUIRE(form);
        UPDRAFT_COMPARE(form->product(), QString("acme-app"));
        UPDRAFT_COMPARE(form->version(), QString("2.1.0"));
        world.click("no");
        world.software()->shelf()->select("viewer");
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "sendUpdate"), QString("Send update…"));
        world.click("sendUpdate");
        UPDRAFT_COMPARE(form->product(), QString("viewer"));
        REQUIRE(world.desk()->sending()->target()->target().isEmpty());
        UPDRAFT_COMPARE(form->version(), QString());
    }

    void aViewerOnlyLooks()
    {
        World world;
        world.fill();
        world.enter("vera");
        world.go();
        UPDRAFT_TRY_COMPARE(world.software()->shelf()->rowCount(), 2, 10000);
        world.click("row-acme-app");
        UPDRAFT_TRY(QuickLook::item(world.w(), "sendUpdate"), 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "sendUpdate"));
        REQUIRE(QuickLook::text(world.w(), "whyNot").contains("operator"));
    }

    // The packager is a part of this page. It needs no server, and what was filled in stays when it is closed.
    void softwareIsAddedHere()
    {
        World world;
        QTemporaryDir dir;
        RolloutPlans plans(&world.client, dir.path());
        world.desk()->setRolloutPlans(&plans);
        world.software()->setView(SoftwareDesk::Installed);
        world.desk()->setAdding(true);
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Software));
        UPDRAFT_TRY(QuickLook::item(world.w(), "addTitle"), 5000);
        REQUIRE(!QuickLook::item(world.w(), "state"));
        QFile script(dir.filePath("tidy 1.2.sh"));
        REQUIRE((script.open(QIODevice::WriteOnly) && script.write("#!/bin/sh\necho tidy\n") > 0));
        script.close();
        world.desk()->packager()->open(script.fileName());
        UPDRAFT_TRY_COMPARE(int(world.desk()->packager()->stage()), int(packager_ui::PackagerDesk::Filling), 10000);
        world.fill();
        world.enter("oscar");
        world.client.refresh();
        UPDRAFT_TRY_COMPARE(world.software()->shelf()->rowCount(), 2, 10000);
        world.look("software-2-add");
        REQUIRE(!QuickLook::enabled(world.w(), "addSoftware"));
        world.click("row-viewer");
        REQUIRE(!world.desk()->adding());
        world.click("addSoftware");
        UPDRAFT_COMPARE(int(world.desk()->packager()->stage()), int(packager_ui::PackagerDesk::Filling));
        world.click("addClose");
        REQUIRE((!world.desk()->adding() && world.desk()->place() == ConsoleDesk::Software));
        emit world.desk()->packager()->rolloutRequested("viewer", "1.0.0");
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Rollouts));
    }
};

UPDRAFT_CASE(TstSoftwareQuick, productsAndTheirVersions)
UPDRAFT_CASE(TstSoftwareQuick, anUpdateIsSentFromHere)
UPDRAFT_CASE(TstSoftwareQuick, aViewerOnlyLooks)
UPDRAFT_CASE(TstSoftwareQuick, softwareIsAddedHere)
