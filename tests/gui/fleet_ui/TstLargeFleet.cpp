// The console's window with a thousand machines, on a stand-in server that counts what it is asked. What may not grow
// with the size of the fleet is held to a number; how long it takes is only written down (UPDRAFT_TIMES=1), because
// that is the computer's.
#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "LargeFleet.h"
#include "LargeFleetWorld.h"
#include "support/Test.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/fleet_ui/LiveTimer.h"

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
        LargeFleetWorld w;
        const auto what = [&]
        {
            emit w.client.machinesChanged();
        };

        CHECK(w.cost("machines come, nothing else", what) <= 1);
        const auto commandsCome = [&]
        {
            emit w.client.commandsChanged();
        };

        CHECK(w.cost("commands come, nothing else", commandsCome) <= 1);
        w.desk()->setPlace(ConsoleDesk::Machines);
        w.rest();
        const auto machinesCome = [&]
        {
            emit w.client.machinesChanged();
        };

        CHECK(w.cost("machines come, on Machines", machinesCome) <= 1);
        w.desk()->setPlace(ConsoleDesk::Scripts);
        w.rest();
        const auto machinesComeOnScripts = [&]
        {
            emit w.client.machinesChanged();
        };

        CHECK(w.cost("machines come, on Scripts", machinesComeOnScripts) <= 1);
        const auto refreshAll = [&]
        {
            w.client.refresh();
            w.rest();
        };

        CHECK(w.cost("all four lists, asked for", refreshAll) <= 4);
    }

    void whatAPersonDoesCosts()
    {
        LargeFleetWorld w;
        w.desk()->setPlace(ConsoleDesk::Machines);
        w.rest();
        auto* m = w.machines();
        const auto what = [&]
        {
            m->setSearch("h");
        };

        CHECK(w.cost("search: one letter", what) == 0);
        const auto searchBothWords = [&]
        {
            m->setSearch("99 Host");
        };

        CHECK(w.cost("search: a name",
                     searchBothWords) == 0); // both words, in any order
        CHECK(m->list()->count() == 19);
        const auto clearSearch = [&]
        {
            m->setSearch({});
        };

        CHECK(w.cost("search: cleared", clearSearch) == 0);
        const auto chooseAll = [&]
        {
            m->list()->chooseAll();
        };

        CHECK(w.cost("select all", chooseAll) == 0);
        CHECK(m->chosen() == LargeFleet::kMachines);
        const auto machinesComeSelected = [&]
        {
            emit w.client.machinesChanged();
        };

        CHECK(w.cost("machines come, all selected", machinesComeSelected) <= 1);
        const auto chooseNone = [&]
        {
            m->list()->clear();
        };

        w.cost("select none", chooseNone);
        const auto sortByCompliance = [&]
        {
            m->sortBy(MachinesDesk::Compliance);
        };

        CHECK(w.cost("sort", sortByCompliance) == 0);
    }

    // The arrows go on from the selected row, also from one that is scrolled out of view and so has no item.
    void theKeysGoOnFromTheSelectedRow()
    {
        LargeFleetWorld w;
        w.desk()->showCommands();
        auto* c = w.desk()->rollouts()->commands();
        const auto row = [&]
        {
            return c->list()->rowOf(c->chosen());
        };

        QQuickItem* list = QuickLook::item(w.made->window(), "commands");
        REQUIRE(list);
        list->forceActiveFocus(Qt::TabFocusReason);
        const auto key = [&](Qt::Key k)
        {
            QTest::keyClick(w.made->window(), k);
            QuickLook::settle();
            return row();
        };

        c->choose(c->list()->rows()[80].value("key").toString());
        list->setProperty("contentY", 0);
        QuickLook::settle();
        REQUIRE(!QuickLook::item(w.made->window(), "row-" + c->chosen()));
        CHECK(key(Qt::Key_Down) == 81);
        CHECK(QuickLook::item(w.made->window(), "row-" + c->chosen())); // and it is in view
        CHECK(key(Qt::Key_End) == LargeFleet::kCommands - 1);
        CHECK(key(Qt::Key_Down) == LargeFleet::kCommands - 1);
        const int up = key(Qt::Key_PageUp);
        CHECK((up < LargeFleet::kCommands - 5 && up > LargeFleet::kCommands - 40));
        CHECK(key(Qt::Key_PageDown) == LargeFleet::kCommands - 1);
        CHECK(key(Qt::Key_Home) == 0);
    }

    // Rushing through the list asks about the machine one stops at, and a refresh that brings nothing new asks nothing
    // again.
    void oneMachineIsNotAskedAboutAgainAndAgain()
    {
        LargeFleetWorld w;
        w.desk()->setPlace(ConsoleDesk::Machines);
        w.rest();
        auto* m = w.machines();
        w.details = 0;

        for (int i = 0; i < 20; ++i)
        {
            m->list()->step(1, false);
        }

        w.rest();
        const int stepping = w.details;
        w.details = 0;

        for (int i = 0; i < 3; ++i)
        {
            emit w.client.machinesChanged();
            w.rest();
        }

        const int again = w.details;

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
        LargeFleetWorld w;
        auto* m = w.machines();
        m->find("disk.free < 10 GB", true);
        UPDRAFT_TRY_COMPARE(m->list()->count(), 1, 10000);
        m->list()->choose(QString::fromStdString(LargeFleet::id(3)));
        UPDRAFT_TRY(m->detail()->known(), 10000);
        w.down = true;
        w.client.refresh();
        m->again();
        m->detail()->ask();
        UPDRAFT_TRY((m->stale() && !m->detail()->stale().isEmpty()), 10000);
        w.rest();
        w.down = false;
        w.client.refresh();
        UPDRAFT_TRY(!m->stale(), 10000);
        UPDRAFT_TRY(m->detail()->stale().isEmpty(), 10000);
        UPDRAFT_COMPARE(m->found(), QString("Holds for 1 machine"));
        UPDRAFT_COMPARE(m->chosen(), 1);
    }

    // Before the first answer, and without one, the overview and the commands don't look like an empty fleet's.
    void nothingKnownIsNotAnEmptyFleet()
    {
        LargeFleetWorld w;
        QtFleetClient client;
        ConsoleCore core{ &client };
        FleetWindow made{ &core };
        made.show();
        w.down = true;
        const QUrl url(QStringLiteral("http://127.0.0.1:%1").arg(w.server.port()));
        REQUIRE(client.setServer(url, "admin").isEmpty());
        core.session()->useSharedToken(url, "admin");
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
        w.down = false;
        client.refresh();
        UPDRAFT_TRY_COMPARE(commands->state(), int(CommandsDesk::Shown), 20000);
    }

    void whoGetsItCosts()
    {
        LargeFleetWorld w;
        TargetModel t;
        t.setMachines(w.client.machines());
        t.setKind(TargetModel::Chosen);
        const auto what = [&]
        {
            t.tickShown();
        };

        w.cost("send: tick all", what);
        CHECK(t.ticked() == LargeFleet::kMachines);
        const auto searchLetter = [&]
        {
            t.setSearch("h");
        };

        w.cost("send: a letter", searchLetter);
        const auto machinesCome = [&]
        {
            t.setMachines(w.client.machines());
        };

        w.cost("send: machines come", machinesCome);
        const auto untickAll = [&]
        {
            t.tickShown();
        };

        w.cost("send: untick all", untickAll);
        CHECK(t.ticked() == 0);
    }

    void otherRulesAreAskedAbout()
    {
        LargeFleetWorld w;
        w.desk()->setPlace(ConsoleDesk::Machines);
        w.machines()->list()->step(1, false);
        w.rest();
        w.details = 0;
        emit w.client.complianceChanged(); // asks for the rules
        w.rest();
        CHECK(w.details == 0); // the same ones

        {
            const std::lock_guard l(w.server.mutex());
            w.answers["/admin/rules"] = R"({"rules":[{"id":"disk","title":"Disk"}]})";
        }

        emit w.client.complianceChanged(); // asks for the rules
        UPDRAFT_TRY(w.details > 0, 10000);
    }

    // Whoever is in a named group and named as well counts once; a machine nobody knows any more still counts as one
    // that was asked.
    void howManyACommandIsFor()
    {
        LargeFleetWorld w;
        const auto n = [&](const char* id, const char* targets)
        {
            return w.core.resultsDesk()->targeted(
                { { "id", id }, { "targets", QJsonDocument::fromJson(targets).object() } });
        };

        CHECK(n("a", R"({"all":true})") == LargeFleet::kMachines);
        CHECK(n("b", R"({"host_groups":["group1"]})") == 84);
        CHECK(
            n("c",
              R"({"host_groups":["group1"],"machines":["00000000000000000000000000000002","00000000000000000000000000000001"]})") ==
            85);
        CHECK(n("d", R"({"machines":["ffffffffffffffffffffffffffffffff"]})") == 1);
        CHECK(n("e", R"({})") == 0);
    }

    // Hints while an answer is on its way bring no second question; one that took long is followed by a pause.
    void aDearAnswerIsWaitedFor()
    {
        QtFleetClient client;
        LiveTimer t(&client);
        t.setInterval(20);
        int ticks = 0;
        const auto onTimeout = [&]
        {
            ++ticks;
        };

        QObject::connect(&t, &LiveTimer::timeout, &t, onTimeout);
        t.start();
        UPDRAFT_TRY(ticks > 1, 5000); // without a line it goes by the interval, whatever is on its way
        t.asked();
        test::Wait::wait(30);
        t.answered();
        const int then = ticks;
        UPDRAFT_TRY(ticks > then, 5000);
        t.stop();
        CHECK(!t.isActive());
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
            QElapsedTimer t;
            t.start();
            FleetWindow made{ &core };
            const auto built = t.elapsed();
            made.show();
            UPDRAFT_TRY(made.window()->isExposed(), 5000);
            made.window()->grabWindow();
            std::printf("%-34s %6lld ms, drawn %lld ms\n", name, static_cast<long long>(built),
                        static_cast<long long>(t.elapsed()));
        }
    }
};

UPDRAFT_CASE(TstLargeFleet, howLongItTakesToShow)
UPDRAFT_CASE(TstLargeFleet, whatARefreshCosts)
UPDRAFT_CASE(TstLargeFleet, whatAPersonDoesCosts)
UPDRAFT_CASE(TstLargeFleet, theKeysGoOnFromTheSelectedRow)
UPDRAFT_CASE(TstLargeFleet, oneMachineIsNotAskedAboutAgainAndAgain)
UPDRAFT_CASE(TstLargeFleet, whatIsOldIsAskedForAgain)
UPDRAFT_CASE(TstLargeFleet, nothingKnownIsNotAnEmptyFleet)
UPDRAFT_CASE(TstLargeFleet, whoGetsItCosts)
UPDRAFT_CASE(TstLargeFleet, otherRulesAreAskedAbout)
UPDRAFT_CASE(TstLargeFleet, howManyACommandIsFor)
UPDRAFT_CASE(TstLargeFleet, aDearAnswerIsWaitedFor)
