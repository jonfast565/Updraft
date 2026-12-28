// Assigning software and answering requests on the Software page of the Qt Quick console, against a real in-process
// fleet server that signs. UPDRAFT_SCREENSHOTS=<dir> saves it in light and dark mode.
#include "AssignedQuickWorld.h"
#include "support/TestMachines.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using test::QuickLook;
using test::TestMachines;

class TstAssignedQuick : public QObject
{
public:
    // Nobody is chosen to start with, and the button says how many it reaches.
    void isFilledIn()
    {
        AssignedQuickWorld world;

        world.begin();
        world.look("assigned-00-empty");
        world.software()->setView(SoftwareDesk::Catalogue);
        world.catalog()->shelf()->select("notes");
        world.look("assigned-01-package");
        world.click("assignPackage");
        UPDRAFT_TRY(QuickLook::item(world.w(), "assignKind"), 5000);

        AssignForm* form = world.form();

        UPDRAFT_COMPARE(form->kind(), int(AssignForm::Nobody));
        UPDRAFT_COMPARE(form->packages()->chosen(), QStringList{ "notes" });
        UPDRAFT_COMPARE(form->packages()->rows()->rows().at(0).value("text").toString(), QString("Notes"));
        UPDRAFT_COMPARE(form->whyNot(), QString("Say which machines get it."));
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        form->setKind(AssignForm::Chosen);
        UPDRAFT_COMPARE(form->whyNot(), QString("Say which machines get it.")); // still nobody
        form->include()->setSearch("nothing like it");
        UPDRAFT_COMPARE(form->include()->rows()->count(), 0);
        world.look("assigned-02-no-match");
        form->include()->setSearch(AssignedQuickWorld::id(0));
        UPDRAFT_COMPARE(form->include()->rows()->count(), 1);
        form->include()->toggle("machine:" + AssignedQuickWorld::id(0));
        form->include()->setSearch({});
        UPDRAFT_TRY_COMPARE(form->verb(), QString("Assign to 1 machine"), 10000);
        form->setKind(AssignForm::Everyone);
        UPDRAFT_COMPARE(form->verb(), QString("Assign")); // the count was for something else
        UPDRAFT_TRY_COMPARE(form->verb(), QString("Assign to 2 machines"), 10000);
        form->setLeavesOut(true);
        form->except()->toggle("machine:" + AssignedQuickWorld::id(1));
        UPDRAFT_TRY_COMPARE(form->verb(), QString("Assign to 1 machine"), 10000);
        form->setRequired(true);
        REQUIRE(!form->required()); // only a standing one can be
        form->setStanding(true);
        REQUIRE(form->required());
        world.look("assigned-03-sheet");
        world.click("yes");
        UPDRAFT_TRY_COMPARE(world.assigned()->list()->count(), 1, 10000);
        UPDRAFT_TRY(!QuickLook::item(world.w(), "assignKind"), 5000);
        UPDRAFT_COMPARE(world.software()->view(), int(SoftwareDesk::Assigned));
        UPDRAFT_COMPARE(world.assigned()->name(), QString("Notes"));

        const QVariantList facts = world.assigned()->facts();

        REQUIRE((facts.at(0).toMap().value("value").toString().startsWith("All machines, but not ") &&
                 facts.at(2).toMap().value("value").toString().startsWith("Nobody")));
    }

    void whatBecameOfIt()
    {
        AssignedQuickWorld world;

        world.begin();
        world.assignTo({ "machine:" + AssignedQuickWorld::id(0), "machine:" + AssignedQuickWorld::id(1) }, false);

        AssignDesk* desk = world.assigned();

        UPDRAFT_TRY_COMPARE(desk->rows()->count(), 2, 10000);
        UPDRAFT_COMPARE(world.said(0), QString("Unknown"));
        REQUIRE(!desk->untold().isEmpty());
        world.has(0, R"([{"id":"atlas","kind":"release","version":"2.1.0","by":"fleet"}])");
        world.has(1, "[]");
        UPDRAFT_TRY_COMPARE(world.said(0), QString("On its way"), 10000);
        UPDRAFT_TRY_COMPARE(world.said(1), QString("Installed"), 10000); // each machine's word comes by itself
        UPDRAFT_TRY((!desk->failed() && desk->untold().isEmpty()), 10000);

        const qint64 number = QDateTime::currentSecsSinceEpoch(); // the number it was given, or a little later

        world.has(1, "[]", R"({"atlas":{"number":)" + std::to_string(number) + R"(,"why":"failed"}})");
        UPDRAFT_TRY(desk->failed(), 10000);
        world.look("assigned-12-failed");
        test::Wait::wait(1100); // numbers rise by the second
        world.click("tryAssigned");
        UPDRAFT_TRY(!desk->failed(), 10000);
    }

    void moreMachinesMatch()
    {
        AssignedQuickWorld world;

        world.begin();

        for (int i = 0; i < 6; ++i)
        {
            world.group(i, i == 0 ? "lab" : "office");
        }

        UPDRAFT_TRY(world.client.machines().size() == 6, 10000);
        UPDRAFT_TRY(world.form()->include(), 1000);
        world.assignTo({ "group:lab" }, true);

        for (int i = 1; i < 6; ++i)
        {
            world.group(i, "lab");
        }

        TestMachines::followAssignments(world.s.server(), base::Time::now());
        world.assigned()->load();
        UPDRAFT_TRY_COMPARE(world.assigned()->waiting(), 1, 10000); // too many to go on alone
        REQUIRE(world.assigned()->asks().startsWith("5 more machines match."));
        world.look("assigned-04-asks");
        world.desk()->setPlace(ConsoleDesk::Overview);
        UPDRAFT_COMPARE(world.assigned()->waitingText(), QString("1 assignment to confirm"));
        world.look("assigned-05-overview");
        world.click("softwareWaiting");
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Software));
        world.click("confirmAssigned");
        UPDRAFT_TRY(QuickLook::item(world.w(), "sureSheet") || QuickLook::item(world.w(), "yes"), 5000);
        world.look("assigned-06-sure");
        world.click("yes");
        UPDRAFT_TRY_COMPARE(world.assigned()->waiting(), 0, 10000);
        UPDRAFT_TRY_COMPARE(world.assigned()->rows()->count(), 6, 10000);
        world.look("assigned-07-machines");
        world.assigned()->setRowSearch(AssignedQuickWorld::id(3));
        UPDRAFT_COMPARE(world.assigned()->rows()->count(), 1);
        world.assigned()->setSearch("nothing like it");
        UPDRAFT_COMPARE(world.assigned()->state(), int(AssignDesk::NoMatch));
        world.look("assigned-08-no-match");
        world.assigned()->setSearch("lab");
        UPDRAFT_COMPARE(world.assigned()->state(), int(AssignDesk::Shown));
        world.assigned()->setSearch({});
        world.click("on-" + AssignedQuickWorld::id(3) + "|atlas"); // goes to the machine
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Machines));
        world.desk()->setPlace(ConsoleDesk::Software);
        world.assigned()->end();
        world.desk()->sure()->yes();
        UPDRAFT_TRY_COMPARE(world.assigned()->state(), int(AssignDesk::Empty), 10000);
    }

    void requestsAreAnswered()
    {
        AssignedQuickWorld world;

        world.begin();
        world.asksFor(0, "notes", "For the\nmeeting <b>today</b>");
        world.asksFor(1, "atlas", "");
        UPDRAFT_TRY_COMPARE(world.assigned()->waiting(), 2, 10000);
        world.assigned()->choose("request:1");
        UPDRAFT_COMPARE(world.assigned()->note(), QString("For the\nmeeting <b>today</b>"));
        world.w()->resize(800, 480);
        world.look("assigned-09-request-smallest");
        world.w()->resize(1180, 720);
        world.look("assigned-10-request");
        world.click("approve");
        UPDRAFT_TRY_COMPARE(world.assigned()->waiting(), 1, 10000);
        UPDRAFT_TRY_COMPARE(world.assigned()->list()->count(), 2, 10000); // it is an assignment for that machine now
        world.assigned()->choose("request:2");
        world.click("decline");
        UPDRAFT_TRY_COMPARE(world.assigned()->waiting(), 0, 10000);
        UPDRAFT_COMPARE(world.assigned()->list()->count(), 1);
    }

    // An operator sees it, and is told why they can't.
    void whoMayNotIsTold()
    {
        AssignedQuickWorld world;

        world.go("oscar");
        world.asksFor(0, "notes", "Please");
        world.software()->setView(SoftwareDesk::Assigned);
        UPDRAFT_TRY_COMPARE(world.assigned()->waiting(), 1, 10000);
        REQUIRE((!QuickLook::enabled(world.w(), "newAssignment") && !QuickLook::enabled(world.w(), "approve")));
        REQUIRE(!world.assigned()->whyNot().isEmpty());
        world.look("assigned-11-operator");
        world.desk()->signOut();
        UPDRAFT_TRY(QuickLook::item(world.w(), "state"), 5000);
        UPDRAFT_COMPARE(world.assigned()->waiting(), 0); // nothing is left of it
    }
};

UPDRAFT_CASE(TstAssignedQuick, isFilledIn)
UPDRAFT_CASE(TstAssignedQuick, whatBecameOfIt)
UPDRAFT_CASE(TstAssignedQuick, moreMachinesMatch)
UPDRAFT_CASE(TstAssignedQuick, requestsAreAnswered)
UPDRAFT_CASE(TstAssignedQuick, whoMayNotIsTold)
