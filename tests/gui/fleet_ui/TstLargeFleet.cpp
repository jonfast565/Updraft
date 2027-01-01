// The console's window with a thousand machines, on a stand-in server that counts what it is asked. What may not grow
// with the size of the fleet is held to a number; how long it takes is only written down (UPDRAFT_TIMES=1), because
// that is the computer's.
#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "LargeFleet.h"
#include "LargeFleetWorld.h"
#include "support/AdminSession.h"
#include "support/Test.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/ResultsDesk.h"
#include "updraft/fleet_forms/LiveTimer.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/FleetWindow.h"

#include <QElapsedTimer>
#include <QJsonDocument>

#include <cstdio>

using namespace updraft;
using namespace updraft::fleet_ui;
using test::QuickLook;

class TstLargeFleet : public QObject
{
public:
    void whatARefreshCosts()
    {
        LargeFleetWorld world;

        const auto what = [&]
        {
            emit world.client.machinesChanged();
        };

        CHECK(world.cost("machines come, nothing else", what) <= 1);

        const auto commandsCome = [&]
        {
            emit world.client.commandsChanged();
        };

        CHECK(world.cost("commands come, nothing else", commandsCome) <= 1);
        world.desk()->setPlace(ConsoleDesk::Machines);
        world.rest();

        const auto machinesCome = [&]
        {
            emit world.client.machinesChanged();
        };

        CHECK(world.cost("machines come, on Machines", machinesCome) <= 1);
        world.desk()->setPlace(ConsoleDesk::Scripts);
        world.rest();

        const auto machinesComeOnScripts = [&]
        {
            emit world.client.machinesChanged();
        };

        CHECK(world.cost("machines come, on Scripts", machinesComeOnScripts) <= 1);

        const auto refreshAll = [&]
        {
            world.client.refresh();
            world.rest();
        };

        CHECK(world.cost("all four lists, asked for", refreshAll) <= 4);
    }

    void whatAPersonDoesCosts()
    {
        LargeFleetWorld world;

        world.desk()->setPlace(ConsoleDesk::Machines);
        world.rest();

        auto* machines = world.machines();

        const auto what = [&]
        {
            machines->setSearch("h");
        };

        CHECK(world.cost("search: one letter", what) == 0);

        const auto searchBothWords = [&]
        {
            machines->setSearch("99 Host");
        };

        CHECK(world.cost("search: a name",
                         searchBothWords) == 0); // both words, in any order
        CHECK(machines->list()->count() == 19);

        const auto clearSearch = [&]
        {
            machines->setSearch({});
        };

        CHECK(world.cost("search: cleared", clearSearch) == 0);

        const auto chooseAll = [&]
        {
            machines->list()->chooseAll();
        };

        CHECK(world.cost("select all", chooseAll) == 0);
        CHECK(machines->chosen() == LargeFleet::kMachines);

        const auto machinesComeSelected = [&]
        {
            emit world.client.machinesChanged();
        };

        CHECK(world.cost("machines come, all selected", machinesComeSelected) <= 1);

        const auto chooseNone = [&]
        {
            machines->list()->clear();
        };

        world.cost("select none", chooseNone);

        const auto sortByCompliance = [&]
        {
            machines->sortBy(MachinesDesk::Compliance);
        };

        CHECK(world.cost("sort", sortByCompliance) == 0);
    }

    // The arrows go on from the selected row, also from one that is scrolled out of view and so has no item.
    void theKeysGoOnFromTheSelectedRow()
    {
        LargeFleetWorld world;

        world.desk()->showCommands();

        auto* commands = world.desk()->rollouts()->commands();

        const auto row = [&]
        {
            return commands->list()->rowOf(commands->chosen());
        };

        QQuickItem* list = QuickLook::item(world.made->window(), "commands");

        REQUIRE(list);
        list->forceActiveFocus(Qt::TabFocusReason);

        const auto key = [&](Qt::Key k)
        {
            QTest::keyClick(world.made->window(), k);
            QuickLook::settle();
            return row();
        };

        commands->choose(commands->list()->rows()[80].value("key").toString());
        list->setProperty("contentY", 0);
        QuickLook::settle();
        REQUIRE(!QuickLook::item(world.made->window(), "row-" + commands->chosen()));
        CHECK(key(Qt::Key_Down) == 81);
        CHECK(QuickLook::item(world.made->window(), "row-" + commands->chosen())); // and it is in view
        CHECK(key(Qt::Key_End) == LargeFleet::kCommands - 1);
        CHECK(key(Qt::Key_Down) == LargeFleet::kCommands - 1);

        const int up = key(Qt::Key_PageUp);

        CHECK((up < LargeFleet::kCommands - 5 && up > LargeFleet::kCommands - 40));
        CHECK(key(Qt::Key_PageDown) == LargeFleet::kCommands - 1);
        CHECK(key(Qt::Key_Home) == 0);
    }

    // A machine's row that scrolled away waits to be deleted. The window can be gone before that.
    void aRowThatWentAsksNoMore()
    {
        QtFleetClient client;
        auto core = std::make_unique<ConsoleCore>(&client);
        auto details = std::make_unique<MachineDetails>(core.get());

        details->show({ QJsonObject{ { "id", "a" } }, QJsonObject{ { "id", "b" } } });

        const QPointer<MachineDetail> row = details->take("a");

        REQUIRE(row);
        details->release("a");
        REQUIRE(row); // what shows it may still look at it
        details.reset();
        core.reset();
        CHECK(!row);
        QTest::qWait(2 * MachineDetail::kPassingMs);
    }

    // Rushing through the list asks about the machine one stops at, and a refresh that brings nothing new asks nothing
    // again.
    void oneMachineIsNotAskedAboutAgainAndAgain()
    {
        LargeFleetWorld world;

        world.desk()->setPlace(ConsoleDesk::Machines);
        world.rest();

        auto* machines = world.machines();

        world.details = 0;

        for (int i = 0; i < 20; ++i)
        {
            machines->list()->step(1, false);
        }

        world.rest();

        const int stepping = world.details;

        world.details = 0;

        for (int i = 0; i < 3; ++i)
        {
            emit world.client.machinesChanged();
            world.rest();
        }

        const int again = world.details;

        if (qEnvironmentVariableIsSet("UPDRAFT_TIMES"))
        {
            std::printf("requests: 20 steps %d, 3 refreshes %d\n", stepping, again);
        }

        CHECK(stepping <= 6); // three requests each: for the first, at once, and for the last
        CHECK(again == 0);
    }

    // The server had a problem and is back with the same machines: what says that it is old goes, without anybody
    // asking.
    void whatIsOldIsAskedForAgain()
    {
        LargeFleetWorld world;
        auto* machines = world.machines();

        machines->find("disk.free < 10 GB", true);
        UPDRAFT_TRY_COMPARE(machines->list()->count(), 1, 10000);
        machines->list()->choose(QString::fromStdString(LargeFleet::id(3)));
        UPDRAFT_TRY(machines->detail()->known(), 10000);
        world.down = true;
        world.client.refresh();
        machines->again();
        machines->detail()->ask();
        UPDRAFT_TRY((machines->stale() && !machines->detail()->stale().isEmpty()), 10000);
        world.rest();
        world.down = false;
        world.client.refresh();
        UPDRAFT_TRY(!machines->stale(), 10000);
        UPDRAFT_TRY(machines->detail()->stale().isEmpty(), 10000);
        UPDRAFT_COMPARE(machines->found(), QString("Holds for 1 machine"));
        UPDRAFT_COMPARE(machines->chosen(), 1);
    }

    // Before the first answer, and without one, the overview and the commands don't look like an empty fleet's.
    void nothingKnownIsNotAnEmptyFleet()
    {
        LargeFleetWorld world;
        QtFleetClient client;
        ConsoleCore core{ &client };
        FleetWindow made{ &core };

        made.show();
        world.down = true;

        const QUrl url(QStringLiteral("http://127.0.0.1:%1").arg(world.server.port()));

        REQUIRE(client.setSession(url, ::updraft::test::AdminSession::get()).isEmpty());
        core.session()->identify();

        auto* commands = made.desk()->rollouts()->commands();

        UPDRAFT_COMPARE(commands->state(), int(CommandsDesk::Loading));
        UPDRAFT_COMPARE(made.desk()->machines()->state(), int(MachinesDesk::Loading));
        QuickLook::settle();
        REQUIRE(QuickLook::item(made.window(), "state")); // in place of the overview
        client.refresh();
        UPDRAFT_TRY_COMPARE(commands->state(), int(CommandsDesk::Failed), 10000);
        REQUIRE(!commands->emptyWords().isEmpty());
        QuickLook::settle();
        REQUIRE(QuickLook::item(made.window(), "state")->property("title").toString().contains("reached"));
        made.desk()->showCommands();
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::item(made.window(), "noCommands")->property("title").toString(),
                        QString("The commands can't be loaded"));
        world.down = false;
        client.refresh();
        UPDRAFT_TRY_COMPARE(commands->state(), int(CommandsDesk::Shown), 20000);
    }

    void whoGetsItCosts()
    {
        LargeFleetWorld world;
        TargetModel model;

        model.setMachines(world.client.machines());
        model.setKind(TargetModel::Chosen);

        const auto what = [&]
        {
            model.tickShown();
        };

        world.cost("send: tick all", what);
        CHECK(model.ticked() == LargeFleet::kMachines);

        const auto searchLetter = [&]
        {
            model.setSearch("h");
        };

        world.cost("send: a letter", searchLetter);

        const auto machinesCome = [&]
        {
            model.setMachines(world.client.machines());
        };

        world.cost("send: machines come", machinesCome);

        const auto untickAll = [&]
        {
            model.tickShown();
        };

        world.cost("send: untick all", untickAll);
        CHECK(model.ticked() == 0);
    }

    void otherRulesAreAskedAbout()
    {
        LargeFleetWorld world;

        world.desk()->setPlace(ConsoleDesk::Machines);
        world.machines()->list()->step(1, false);
        world.rest();
        world.details = 0;
        emit world.client.complianceChanged(); // asks for the rules
        world.rest();
        CHECK(world.details == 0); // the same ones

        {
            const std::lock_guard guard(world.server.mutex());

            world.answers["/admin/rules"] = R"({"rules":[{"id":"disk","title":"Disk"}]})";
        }

        emit world.client.complianceChanged(); // asks for the rules
        UPDRAFT_TRY(world.details > 0, 10000);
    }

    // Whoever is in a named group and named as well counts once; a machine nobody knows any more still counts as one
    // that was asked.
    void howManyACommandIsFor()
    {
        LargeFleetWorld world;

        const auto one = [&](const char* id, const char* targets)
        {
            return world.core.resultsDesk()->targeted(
                { { "id", id }, { "targets", QJsonDocument::fromJson(targets).object() } });
        };

        CHECK(one("a", R"({"all":true})") == LargeFleet::kMachines);
        CHECK(one("b", R"({"host_groups":["group1"]})") == 84);
        CHECK(
            one("c",
                R"({"host_groups":["group1"],"machines":["00000000000000000000000000000002","00000000000000000000000000000001"]})") ==
            85);
        CHECK(one("d", R"({"machines":["ffffffffffffffffffffffffffffffff"]})") == 1);
        CHECK(one("e", R"({})") == 0);
    }

    // Hints while an answer is on its way bring no second question; one that took long is followed by a pause.
    void aDearAnswerIsWaitedFor()
    {
        QtFleetClient client;
        LiveTimer timer(&client);

        timer.setInterval(20);

        int ticks = 0;

        const auto onTimeout = [&]
        {
            ++ticks;
        };

        QObject::connect(&timer, &LiveTimer::timeout, &timer, onTimeout);
        timer.start();
        UPDRAFT_TRY(ticks > 1, 5000); // without a line it goes by the interval, whatever is on its way
        timer.asked();
        test::Wait::wait(30);
        timer.answered();

        const int then = ticks;

        UPDRAFT_TRY(ticks > then, 5000);
        timer.stop();
        CHECK(!timer.isActive());
    }

    void howLongItTakesToShow()
    {
        if (!qEnvironmentVariableIsSet("UPDRAFT_TIMES"))
        {
            return;
        }

        QtFleetClient client;
        ConsoleCore core{ &client };
        for (const char* name : { "window made, first", "window made, again" })
        {
            QElapsedTimer timer;

            timer.start();

            FleetWindow made{ &core };
            const auto built = timer.elapsed();

            made.show();
            UPDRAFT_TRY(made.window()->isExposed(), 5000);
            made.window()->grabWindow();
            std::printf("%-34s %6lld ms, drawn %lld ms\n", name, static_cast<long long>(built),
                        static_cast<long long>(timer.elapsed()));
        }
    }
};

UPDRAFT_CASE(TstLargeFleet, howLongItTakesToShow)
UPDRAFT_CASE(TstLargeFleet, whatARefreshCosts)
UPDRAFT_CASE(TstLargeFleet, whatAPersonDoesCosts)
UPDRAFT_CASE(TstLargeFleet, theKeysGoOnFromTheSelectedRow)
UPDRAFT_CASE(TstLargeFleet, aRowThatWentAsksNoMore)
UPDRAFT_CASE(TstLargeFleet, oneMachineIsNotAskedAboutAgainAndAgain)
UPDRAFT_CASE(TstLargeFleet, whatIsOldIsAskedForAgain)
UPDRAFT_CASE(TstLargeFleet, nothingKnownIsNotAnEmptyFleet)
UPDRAFT_CASE(TstLargeFleet, whoGetsItCosts)
UPDRAFT_CASE(TstLargeFleet, otherRulesAreAskedAbout)
UPDRAFT_CASE(TstLargeFleet, howManyACommandIsFor)
UPDRAFT_CASE(TstLargeFleet, aDearAnswerIsWaitedFor)
