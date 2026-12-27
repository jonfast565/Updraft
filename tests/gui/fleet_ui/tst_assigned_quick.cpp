// Assigning software and answering requests on the Software page of the Qt Quick console, against a real in-process fleet server that signs.
// UPDRAFT_SCREENSHOTS=<dir> saves it in light and dark mode.
#include "../../support/TestMachines.h"
#include "CatalogueWorld.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Json;
using test::QuickLook;
using test::TestMachines;

namespace
{

struct World : test::World
{
    AssignDesk* assigned() const { return software()->assigned(); }

    AssignForm* form() const { return assigned()->form(); }

    static QString id(int i) { return QStringLiteral("00000000000000%1").arg(10 + i); }

    // Which of the catalogue it has, and what became of the rest: "" doesn't tell.
    void has(int i, const std::string& packages, const std::string& missing = "{}") const
    {
        report(R"({"type":"software","machine":")" + id(i).toStdString() + R"(","catalog":1,"manager":"","packages":)" +
               packages + R"(,"missing":)" + missing + "}");
    }

    void asksFor(int i, const char* package, const char* note) const
    {
        report(Json()
                   .set("type", "software_request")
                   .set("machine", id(i).toStdString())
                   .set("package", package)
                   .set("note", note)
                   .dump());
    }

    void group(int i, const char* name) const
    {
        report(R"({"type":"state","machine":")" + id(i).toStdString() +
               R"(","platform":"macos-arm64","agent":"1.2.0","host_groups":[")" + name + R"("],"products":[]})");
    }

    void begin(const QString& who = "alice")
    {
        go(who);
        offer("notes", { { "name", "Notes" } });
        offer("atlas", { { "name", "Atlas" } });
        software()->setView(SoftwareDesk::Assigned);
        UPDRAFT_TRY_COMPARE(assigned()->state(), int(AssignDesk::Empty), 10000);
        UPDRAFT_TRY(core.sorting()->known(), 10000);
    }

    void assignTo(const QStringList& keys, bool standing) const
    {
        assigned()->create("atlas");
        form()->setKind(AssignForm::Chosen);

        for (const QString& k : keys)
        {
            form()->include()->toggle(k);
        }

        form()->setStanding(standing);
        UPDRAFT_TRY_MESSAGE(form()->whyNot().isEmpty(), qPrintable(form()->whyNot()), 10000);
        form()->save();
        UPDRAFT_TRY_COMPARE(assigned()->list()->count(), 1, 10000);
    }

    QString said(int row) const { return assigned()->rows()->rows().at(row).value("said").toString(); }
};

} // namespace

class TstAssignedQuick : public QObject
{
public:
    // Nobody is chosen to start with, and the button says how many it reaches.
    void isFilledIn()
    {
        World w;
        w.begin();
        w.look("assigned-00-empty");
        w.software()->setView(SoftwareDesk::Catalogue);
        w.catalog()->shelf()->select("notes");
        w.look("assigned-01-package");
        w.click("assignPackage");
        UPDRAFT_TRY(QuickLook::item(w.w(), "assignKind"), 5000);
        AssignForm* f = w.form();
        UPDRAFT_COMPARE(f->kind(), int(AssignForm::Nobody));
        UPDRAFT_COMPARE(f->packages()->chosen(), QStringList{ "notes" });
        UPDRAFT_COMPARE(f->packages()->rows()->rows().at(0).value("text").toString(), QString("Notes"));
        UPDRAFT_COMPARE(f->whyNot(), QString("Say which machines get it."));
        REQUIRE(!QuickLook::enabled(w.w(), "yes"));
        f->setKind(AssignForm::Chosen);
        UPDRAFT_COMPARE(f->whyNot(), QString("Say which machines get it.")); // still nobody
        f->include()->setSearch("nothing like it");
        UPDRAFT_COMPARE(f->include()->rows()->count(), 0);
        w.look("assigned-02-no-match");
        f->include()->setSearch(World::id(0));
        UPDRAFT_COMPARE(f->include()->rows()->count(), 1);
        f->include()->toggle("machine:" + World::id(0));
        f->include()->setSearch({});
        UPDRAFT_TRY_COMPARE(f->verb(), QString("Assign to 1 machine"), 10000);
        f->setKind(AssignForm::Everyone);
        UPDRAFT_COMPARE(f->verb(), QString("Assign")); // the count was for something else
        UPDRAFT_TRY_COMPARE(f->verb(), QString("Assign to 2 machines"), 10000);
        f->setLeavesOut(true);
        f->except()->toggle("machine:" + World::id(1));
        UPDRAFT_TRY_COMPARE(f->verb(), QString("Assign to 1 machine"), 10000);
        f->setRequired(true);
        REQUIRE(!f->required()); // only a standing one can be
        f->setStanding(true);
        REQUIRE(f->required());
        w.look("assigned-03-sheet");
        w.click("yes");
        UPDRAFT_TRY_COMPARE(w.assigned()->list()->count(), 1, 10000);
        UPDRAFT_TRY(!QuickLook::item(w.w(), "assignKind"), 5000);
        UPDRAFT_COMPARE(w.software()->view(), int(SoftwareDesk::Assigned));
        UPDRAFT_COMPARE(w.assigned()->name(), QString("Notes"));
        const QVariantList facts = w.assigned()->facts();
        REQUIRE((facts.at(0).toMap().value("value").toString().startsWith("All machines, but not ") &&
                 facts.at(2).toMap().value("value").toString().startsWith("Nobody")));
    }

    void whatBecameOfIt()
    {
        World w;
        w.begin();
        w.assignTo({ "machine:" + World::id(0), "machine:" + World::id(1) }, false);
        AssignDesk* d = w.assigned();
        UPDRAFT_TRY_COMPARE(d->rows()->count(), 2, 10000);
        UPDRAFT_COMPARE(w.said(0), QString("Unknown"));
        REQUIRE(!d->untold().isEmpty());
        w.has(0, R"([{"id":"atlas","kind":"release","version":"2.1.0","by":"fleet"}])");
        w.has(1, "[]");
        UPDRAFT_TRY_COMPARE(w.said(0), QString("On its way"), 10000);
        UPDRAFT_COMPARE(w.said(1), QString("Installed"));
        REQUIRE((!d->failed() && d->untold().isEmpty()));
        const qint64 number = QDateTime::currentSecsSinceEpoch(); // the number it was given, or a little later
        w.has(1, "[]", R"({"atlas":{"number":)" + std::to_string(number) + R"(,"why":"failed"}})");
        UPDRAFT_TRY(d->failed(), 10000);
        w.look("assigned-12-failed");
        test::Wait::wait(1100); // numbers rise by the second
        w.click("tryAssigned");
        UPDRAFT_TRY(!d->failed(), 10000);
    }

    void moreMachinesMatch()
    {
        World w;
        w.begin();

        for (int i = 0; i < 6; ++i)
        {
            w.group(i, i == 0 ? "lab" : "office");
        }

        UPDRAFT_TRY(w.client.machines().size() == 6, 10000);
        UPDRAFT_TRY(w.form()->include(), 1000);
        w.assignTo({ "group:lab" }, true);

        for (int i = 1; i < 6; ++i)
        {
            w.group(i, "lab");
        }

        TestMachines::followAssignments(w.s.server(), base::Time::now());
        w.assigned()->load();
        UPDRAFT_TRY_COMPARE(w.assigned()->waiting(), 1, 10000); // too many to go on alone
        REQUIRE(w.assigned()->asks().startsWith("5 more machines match."));
        w.look("assigned-04-asks");
        w.desk()->setPlace(ConsoleDesk::Overview);
        UPDRAFT_COMPARE(w.assigned()->waitingText(), QString("1 assignment to confirm"));
        w.look("assigned-05-overview");
        w.click("softwareWaiting");
        UPDRAFT_COMPARE(w.desk()->place(), int(ConsoleDesk::Software));
        w.click("confirmAssigned");
        UPDRAFT_TRY(QuickLook::item(w.w(), "sureSheet") || QuickLook::item(w.w(), "yes"), 5000);
        w.look("assigned-06-sure");
        w.click("yes");
        UPDRAFT_TRY_COMPARE(w.assigned()->waiting(), 0, 10000);
        UPDRAFT_TRY_COMPARE(w.assigned()->rows()->count(), 6, 10000);
        w.look("assigned-07-machines");
        w.assigned()->setRowSearch(World::id(3));
        UPDRAFT_COMPARE(w.assigned()->rows()->count(), 1);
        w.assigned()->setSearch("nothing like it");
        UPDRAFT_COMPARE(w.assigned()->state(), int(AssignDesk::NoMatch));
        w.look("assigned-08-no-match");
        w.assigned()->setSearch("lab");
        UPDRAFT_COMPARE(w.assigned()->state(), int(AssignDesk::Shown));
        w.assigned()->setSearch({});
        w.click("on-" + World::id(3) + "|atlas"); // goes to the machine
        UPDRAFT_COMPARE(w.desk()->place(), int(ConsoleDesk::Machines));
        w.desk()->setPlace(ConsoleDesk::Software);
        w.assigned()->end();
        w.desk()->sure()->yes();
        UPDRAFT_TRY_COMPARE(w.assigned()->state(), int(AssignDesk::Empty), 10000);
    }

    void requestsAreAnswered()
    {
        World w;
        w.begin();
        w.asksFor(0, "notes", "For the\nmeeting <b>today</b>");
        w.asksFor(1, "atlas", "");
        UPDRAFT_TRY_COMPARE(w.assigned()->waiting(), 2, 10000);
        w.assigned()->choose("request:1");
        UPDRAFT_COMPARE(w.assigned()->note(), QString("For the\nmeeting <b>today</b>"));
        w.w()->resize(800, 480);
        w.look("assigned-09-request-smallest");
        w.w()->resize(1180, 720);
        w.look("assigned-10-request");
        w.click("approve");
        UPDRAFT_TRY_COMPARE(w.assigned()->waiting(), 1, 10000);
        UPDRAFT_TRY_COMPARE(w.assigned()->list()->count(), 2, 10000); // it is an assignment for that machine now
        w.assigned()->choose("request:2");
        w.click("decline");
        UPDRAFT_TRY_COMPARE(w.assigned()->waiting(), 0, 10000);
        UPDRAFT_COMPARE(w.assigned()->list()->count(), 1);
    }

    // An operator sees it, and is told why they can't.
    void whoMayNotIsTold()
    {
        World w;
        w.go("oscar");
        w.asksFor(0, "notes", "Please");
        w.software()->setView(SoftwareDesk::Assigned);
        UPDRAFT_TRY_COMPARE(w.assigned()->waiting(), 1, 10000);
        REQUIRE((!QuickLook::enabled(w.w(), "newAssignment") && !QuickLook::enabled(w.w(), "approve")));
        REQUIRE(!w.assigned()->whyNot().isEmpty());
        w.look("assigned-11-operator");
        w.desk()->signOut();
        UPDRAFT_TRY(QuickLook::item(w.w(), "state"), 5000);
        UPDRAFT_COMPARE(w.assigned()->waiting(), 0); // nothing is left of it
    }
};

UPDRAFT_CASE(TstAssignedQuick, isFilledIn)
UPDRAFT_CASE(TstAssignedQuick, whatBecameOfIt)
UPDRAFT_CASE(TstAssignedQuick, moreMachinesMatch)
UPDRAFT_CASE(TstAssignedQuick, requestsAreAnswered)
UPDRAFT_CASE(TstAssignedQuick, whoMayNotIsTold)
