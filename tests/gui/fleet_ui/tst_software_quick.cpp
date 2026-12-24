// The Software page of the Qt Quick console, against a real in-process fleet server.
// UPDRAFT_SCREENSHOTS=<dir> saves it in light and dark mode.
#include "../support/FleetPeople.h"
#include "updraft/fleet_ui/SendForms.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using test::FleetPeople;
using test::QuickLook;

namespace {

struct World : FleetPeople {
    SoftwareDesk *software() const { return desk()->software(); }
    void machine(int i, const std::string &products) const
    {
        report(R"({"type":"state","machine":"00000000000000)" + std::to_string(10 + i) + R"(","platform":"macos-arm64","agent":"1.2.0","products":[)" + products + "]}");
    }
    static std::string product(const std::string &name, const std::string &version, const std::string &more = {})
    {
        return R"({"product":")" + name + R"(","installed":")" + version + R"(","channel":"stable","install_mode":"auto")" + more + "}";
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
        client.refresh();
    }
};

} // namespace

class TstSoftwareQuick : public QObject {
public:
    void productsAndTheirVersions()
    {
        World world;
        world.go();
        REQUIRE(QuickLook::item(world.w(), "state"));                     // not signed in: that, and nothing else
        world.enter("alice");
        UPDRAFT_TRY_COMPARE(world.software()->state(), int(SoftwareDesk::Empty), 10000);
        REQUIRE(QuickLook::item(world.w(), "noSoftware"));
        world.look("software-0-none");
        world.fill();
        world.go();
        UPDRAFT_TRY_COMPARE(world.software()->list()->count(), 2, 10000);
        UPDRAFT_COMPARE(world.software()->chosen(), QString("acme-app"));   // the first, so the page is not empty
        UPDRAFT_COMPARE(world.software()->line(), QString("4 machines, 3 behind 2.1.0"));
        UPDRAFT_COMPARE(world.software()->vendor(), QString("Installed by the vendor's own installer on 1."));
        const auto &versions = world.software()->versions()->rows();
        UPDRAFT_COMPARE(int(versions.size()), 3);
        UPDRAFT_COMPARE(versions[0].value("version").toString(), QString("2.1.0"));   // newest first
        UPDRAFT_COMPARE(versions[1].value("machines").toInt(), 2);
        UPDRAFT_COMPARE(versions[1].value("share").toDouble(), 0.5);
        world.look("software-1-behind");
        world.click("row-viewer");
        UPDRAFT_COMPARE(world.software()->line(), QString("1 machine, on 1.0.0"));
        world.client.refresh();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(world.software()->chosen(), QString("viewer"));     // a refresh keeps what is chosen
        world.desk()->signOut();
        UPDRAFT_TRY_COMPARE(world.software()->list()->count(), 0, 5000);
    }

    // For nobody yet, with the newest version only when somebody is behind.
    void anUpdateIsPushedFromHere()
    {
        World world;
        world.fill();
        world.enter("oscar");
        world.go();
        UPDRAFT_TRY_COMPARE(world.software()->list()->count(), 2, 10000);
        world.click("pushUpdate");
        UPDRAFT_TRY(QuickLook::item(world.w(), "action"), 5000);
        const auto *form = qobject_cast<ActionForm *>(world.desk()->sending()->form());
        REQUIRE(form);
        UPDRAFT_COMPARE(form->product(), QString("acme-app"));
        UPDRAFT_COMPARE(form->version(), QString("2.1.0"));
        world.click("no");
        world.software()->choose("viewer");
        world.click("pushUpdate");
        UPDRAFT_COMPARE(form->product(), QString("viewer"));
        UPDRAFT_COMPARE(form->version(), QString());
    }

    void aViewerOnlyLooks()
    {
        World world;
        world.fill();
        world.enter("vera");
        world.go();
        UPDRAFT_TRY_COMPARE(world.software()->list()->count(), 2, 10000);
        UPDRAFT_TRY(QuickLook::item(world.w(), "pushUpdate"), 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "pushUpdate"));
        REQUIRE(QuickLook::text(world.w(), "whyNot").contains("operator"));
    }
};

UPDRAFT_CASE(TstSoftwareQuick, productsAndTheirVersions)
UPDRAFT_CASE(TstSoftwareQuick, anUpdateIsPushedFromHere)
UPDRAFT_CASE(TstSoftwareQuick, aViewerOnlyLooks)
