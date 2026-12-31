// The console's Services and logs window, end to end with real parts: the fleet server with its relay and an agent
// whose owner allowed it. The machine itself is made up: nothing here is started or stopped. UPDRAFT_SCREENSHOTS=<dir>
// saves the window.
#include "ManageQuickRig.h"
#include "support/Test.h"
#include "support/TestMachines.h"
#include "support/TestUtil.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/session_ui/ManageDesk.h"
#include "updraft/ui/QtAgentClient.h"

#include <QGuiApplication>
#include <QSignalSpy>
#include <QTimer>

using namespace updraft;
using fleet_ui::ManageDesk;
using fleet_ui::ManageList;
using manage::LogLevel;
using test::QuickLook;

class TstManageQuick
{
public:
    void cleanup() { keys::KeyRing::use(nullptr); }

    void servicesAreFoundStoppedAndStarted()
    {
        ManageQuickRig rig;
        ui::QtAgentClient tray({ QString::fromStdString(rig.dir.filePath("a")) });
        QSignalSpy told(&tray, &ui::QtAgentClient::sessionNotice);

        tray.start();
        UPDRAFT_TRY(tray.connected(), 5000);

        QQuickWindow* window = rig.c->w();

        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "manage-1-ask");
        rig.start(true);

        ManageList* list = rig.desk()->services();

        UPDRAFT_TRY(list->state() == ManageList::Filled, 5000);
        UPDRAFT_COMPARE(list->rows()->count(), 7);
        REQUIRE((!QuickLook::enabled(window, "act-stop") && rig.c->text("servicesWhy") == "Choose a service first."));
        list->choose("ssh.service");
        QuickLook::settle();
        REQUIRE((QuickLook::enabled(window, "act-stop") && QuickLook::enabled(window, "act-restart") &&
                 !QuickLook::enabled(window, "act-start")));
        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "manage-2-services");
        REQUIRE(rig.c->click("act-stop"));
        QuickLook::snapBoth(window, "manage-3-stop");
        rig.c->answer(false);
        REQUIRE(rig.told().empty());
        REQUIRE(rig.c->click("act-stop"));
        rig.c->answer(true);
        UPDRAFT_TRY(rig.c->text("said") == "ssh.service has stopped.", 5000);
        REQUIRE(rig.told() == std::vector<std::string>{ "Stop ssh.service" });
        UPDRAFT_TRY(QuickLook::enabled(window, "act-start"), 5000); // the list was read again
        REQUIRE(rig.c->click("act-start"));                         // loses nothing: not asked
        UPDRAFT_TRY(rig.told().size() == 2, 5000);
        UPDRAFT_TRY(QuickLook::enabled(window, "act-stop"),
                    5000); // and again: that would choose anew what is chosen next

        list->choose("updraftd.service");
        QuickLook::settle();
        REQUIRE((!QuickLook::enabled(window, "act-stop") &&
                 rig.c->text("servicesWhy") == ManageDesk::reasonText("own-service")));
        rig.c->write("servicesSearch", "nothing like it");
        REQUIRE((list->state() == ManageList::NoMatch && rig.c->shown("servicesEmpty")));
        rig.c->write("servicesSearch", "web"); // in the description
        UPDRAFT_COMPARE(ManageQuickRig::column(list->rows(), 0), QStringList{ "nginx.service" });

        UPDRAFT_TRY(rig.history().find("ssh.service") != std::string::npos, 5000);
        UPDRAFT_TRY(told.size() >= 1, 5000);
        UPDRAFT_COMPARE(told[0][0].toString(), QString("manage"));
        REQUIRE(rig.c->click("end"));
        rig.c->answer(true);
        UPDRAFT_TRY(!rig.desk()->live() && !rig.desk()->inSession(), 5000);
    }

    void processesAreSortedAndEnded()
    {
        ManageQuickRig rig;

        rig.start(true);

        QQuickWindow* window = rig.c->w();

        REQUIRE(rig.c->click("manageTab1"));

        ManageList* list = rig.desk()->processes();

        UPDRAFT_TRY(list->state() == ManageList::Filled, 5000);
        list->sortBy(2); // memory: the largest first
        UPDRAFT_COMPARE(ManageQuickRig::column(list->rows(), 0), (QStringList{ "postgres", "worker", "systemd" }));
        list->sortBy(2);
        UPDRAFT_COMPARE(ManageQuickRig::column(list->rows(), 0).first(), QString("systemd"));
        list->choose("42/1000");
        QuickLook::settle();
        UPDRAFT_COMPARE(rig.c->text("processesAbout"), QString("worker --jobs 4"));
        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "manage-4-processes");
        REQUIRE(rig.c->click("act-kill"));
        rig.c->answer(true);
        UPDRAFT_TRY(rig.told() == std::vector<std::string>{ "kill 42/1000" }, 5000);
        UPDRAFT_TRY(list->rows()->count() == 2 && list->chosen().isEmpty(), 5000);
        REQUIRE(rig.history().find("--jobs") == std::string::npos); // arguments may hold secrets
    }

    void theLogIsSearchedOnTheMachine()
    {
        ManageQuickRig rig;

        rig.start(false);

        QQuickWindow* window = rig.c->w();
        fleet_ui::ManageLog* log = rig.desk()->log();

        REQUIRE((!rig.desk()->mayControl() && !QuickLook::enabled(window, "act-stop")));
        REQUIRE(rig.c->click("manageTab2"));
        UPDRAFT_TRY(log->rows()->count() == 2, 5000); // errors, from the start
        UPDRAFT_COMPARE(ManageQuickRig::column(log->rows(), 3).first(),
                        QString("still could not bind()")); // the newest first
        UPDRAFT_TRY(!log->busy(), 5000);
        log->setLevel(int(LogLevel::Info));
        UPDRAFT_TRY(log->rows()->count() == 4, 5000);
        log->choose(log->rows()->rows()[1]["key"].toString());
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "manage-5-log");
        rig.c->write("logText", "BIND");
        UPDRAFT_TRY(log->rows()->count() == 2, 5000);
        rig.c->write("logText", "no such words");
        UPDRAFT_TRY(log->state() == ManageList::NoMatch, 5000);
        log->setText({});
        log->setSource("sshd");
        UPDRAFT_TRY(log->rows()->count() == 1, 5000);
        REQUIRE(rig.history().find("Accepted") == std::string::npos);
    }

    // Following goes on for as long as the session, the loader only until the past is there.
    void followingIsNotSearching()
    {
        ManageQuickRig rig;

        {
            const std::lock_guard guard(rig.world.lock);

            rig.world.live =
            {
                {
                    QDateTime::currentMSecsSinceEpoch(),
                    LogLevel::Error,
                    "kernel",
                    "just now"
                }
            };
        }

        rig.start(false);

        fleet_ui::ManageLog* log = rig.desk()->log();

        REQUIRE(rig.c->click("manageTab2"));
        UPDRAFT_TRY(log->rows()->count() == 2 && !log->busy(), 5000);
        REQUIRE(rig.c->click("logFollow"));
        UPDRAFT_TRY(log->rows()->count() == 3, 5000);
        UPDRAFT_COMPARE(ManageQuickRig::column(log->rows(), 3).first(), QString("just now"));
        UPDRAFT_TRY(!log->busy(), 5000);
        REQUIRE((log->follow() && rig.desk()->live()));
        REQUIRE(rig.c->click("manageTab0")); // nobody reads it any more
        UPDRAFT_TRY(rig.world.stopped.load(), 5000);
        REQUIRE(!log->follow());
    }

    void aLongSearchShowsHowFarItIsAndCanBeStopped()
    {
        ManageQuickRig rig;
        rig.world.slowSearch = true;

        rig.start(false);

        QQuickWindow* window = rig.c->w();
        fleet_ui::ManageLog* log = rig.desk()->log();

        REQUIRE(rig.c->click("manageTab2"));
        UPDRAFT_TRY(log->progress() > 0.2, 5000);
        REQUIRE((log->busy() && log->reached().startsWith("Back to ") && rig.c->shown("logSearching")));
        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "manage-7-searching");
        REQUIRE(rig.c->click("logFinish"));
        UPDRAFT_TRY(!log->busy(), 5000);
        REQUIRE((log->rows()->count() == 2 && log->note().startsWith("Searched back to ")));
        log->setText("no such words");
        UPDRAFT_TRY(log->busy() && log->progress() > 0.2, 5000);
        log->finish();
        UPDRAFT_TRY(!log->busy(), 5000);
        REQUIRE((log->state() == ManageList::NoMatch && log->nothing().startsWith("Nothing found back to ")));
        QuickLook::settle();
        QuickLook::snapBoth(window, "manage-8-stopped");
    }

    void anotherSessionStartsAfresh()
    {
        ManageQuickRig rig;

        rig.start(false);
        UPDRAFT_TRY(rig.desk()->services()->state() == ManageList::Filled, 5000);
        REQUIRE(rig.c->click("end"));
        rig.c->answer(true);
        UPDRAFT_TRY(!rig.desk()->live(), 5000);
        REQUIRE((rig.desk()->services()->state() == ManageList::Loading &&
                 rig.desk()->processes()->state() == ManageList::Loading)); // not "none"
    }

    void theMachinesPageOpensIt()
    {
        ManageQuickRig rig;

        rig.c->w()->close();
        UPDRAFT_TRY(rig.c->w() == nullptr, 3000);

        const std::string report =
            R"({"reports":[{"type":"state","machine":")" + rig.c->machine.toStdString() +
            R"(","platform":"macos-arm64","agent":"1.2.0","products":[{"product":"acme-app","installed":"1.0.0","channel":"stable","install_mode":"auto"}]}]})";

        test::TestMachines::report(*rig.server, rig.c->machine.toStdString(), *base::Json::parse(report));
        rig.c->client.refresh();
        UPDRAFT_TRY(!rig.c->client.machines().isEmpty(), 10000);
        rig.c->console->show();
        rig.c->console->desk()->openMachine(rig.c->machine);

        QQuickWindow* window = rig.c->console->window();

        UPDRAFT_TRY(QuickLook::item(window, "manage") != nullptr, 5000);
        QuickLook::snapBoth(window, "manage-6-machine");
        REQUIRE(QuickLook::click(window, "manage"));
        UPDRAFT_TRY(rig.c->w() && rig.c->w()->isVisible(), 3000);
    }

    // What the machine's answers do to the table, without a machine.
    void aSearchThatRunsSaysSo()
    {
        fleet_ui::ManageLog log;
        QSignalSpy wanted(&log, &fleet_ui::ManageLog::wanted);

        log.search();
        UPDRAFT_COMPARE(wanted.size(), 1);
        UPDRAFT_COMPARE(int(log.filter().most), 200);
        log.asked(5);
        REQUIRE((log.busy() && log.state() == ManageList::Loading));
        log.add({ 4, 0, { { 1, LogLevel::Error, "old", "of the search before" } } });
        UPDRAFT_COMPARE(log.rows()->count(), 0);
        log.add({ 5, 0, { { 1, LogLevel::Error, "a", "one" }, { 2, LogLevel::Error, "a", "two\x1b[31m" } } });
        REQUIRE((log.busy() && log.state() == ManageList::Filled));
        log.done(5, "cut");
        REQUIRE((!log.busy() && log.more() && log.note() == "The newest 2. Older ones match too."));
        log.showMore();
        UPDRAFT_COMPARE(int(log.filter().most), int(manage::LogFilter::kMost));
        log.asked(6);
        log.done(6, "permission");
        REQUIRE((log.state() == ManageList::Failed && log.note() == ManageDesk::reasonText("permission")));
        log.asked(7);
        log.add({ 7, 12, {} });
        log.done(7, "");
        REQUIRE(log.state() == ManageList::NoMatch);
        log.setText("x"); // a new search starts small again
        UPDRAFT_COMPARE(int(log.filter().most), 200);
    }

    void theOwnersNoIsShown()
    {
        {
            ManageQuickRig rig(false);

            REQUIRE(rig.c->click("start"));
            UPDRAFT_TRY(rig.c->problem() == ManageDesk::reasonText("manage-off"), 15000);
            REQUIRE(QuickLook::enabled(rig.c->w(), "start"));
        }

        ManageQuickRig rig(true, false);

        REQUIRE((rig.c->click("scope1") && rig.c->click("start")));
        UPDRAFT_TRY(rig.c->problem() == ManageDesk::reasonText("manage-control-off"), 15000);
    }

    // Not of this session: a setting of the machine, which goes on in the console's own window.
    void peopleMayBeLetRestartAService()
    {
        ManageQuickRig rig;

        rig.start(false);

        ManageList* list = rig.desk()->services();

        UPDRAFT_TRY(list->state() == ManageList::Filled, 5000);

        QSignalSpy wanted(&rig.c->core, &fleet_ui::ConsoleCore::settingWanted);

        list->choose("updraftd.service");
        QuickLook::settle();
        REQUIRE(!QuickLook::enabled(rig.c->w(), "act-let"));
        list->choose("cron.service");
        UPDRAFT_TRY(QuickLook::enabled(rig.c->w(), "act-let"), 10000);
        QuickLook::snapBoth(rig.c->w(), "manage-9-let");
        REQUIRE(rig.c->click("act-let"));
        rig.c->answer(false);
        REQUIRE(wanted.isEmpty());
        REQUIRE(rig.c->click("act-let"));
        rig.c->answer(true);
        UPDRAFT_TRY(wanted.size() == 1, 5000);
        REQUIRE((wanted[0][0].toString() == rig.c->machine && wanted[0][1].toString() == "self_service.services" &&
                 wanted[0][2].value<base::Json>().dump() == R"(["cron.service"])"));
        REQUIRE(rig.told().empty());
    }
};

UPDRAFT_CASE(TstManageQuick, servicesAreFoundStoppedAndStarted)
UPDRAFT_CASE(TstManageQuick, processesAreSortedAndEnded)
UPDRAFT_CASE(TstManageQuick, theLogIsSearchedOnTheMachine)
UPDRAFT_CASE(TstManageQuick, followingIsNotSearching)
UPDRAFT_CASE(TstManageQuick, aLongSearchShowsHowFarItIsAndCanBeStopped)
UPDRAFT_CASE(TstManageQuick, anotherSessionStartsAfresh)
UPDRAFT_CASE(TstManageQuick, theMachinesPageOpensIt)
UPDRAFT_CASE(TstManageQuick, aSearchThatRunsSaysSo)
UPDRAFT_CASE(TstManageQuick, theOwnersNoIsShown)
UPDRAFT_CASE(TstManageQuick, peopleMayBeLetRestartAService)
