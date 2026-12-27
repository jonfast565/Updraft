// The console's window with a thousand machines, on a stand-in server that counts what it is asked. What may not grow with the
// size of the fleet is held to a number; how long it takes is only written down (UPDRAFT_TIMES=1), because that is the computer's.
#include "../support/QuickLook.h"
#include "TestHttpServer.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/fleet_ui/LiveTimer.h"

#include <QElapsedTimer>
#include <QJsonDocument>

#include <atomic>
#include <cstdio>
#include "QtTestUtil.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Crypto;
using base::Json;
using test::QuickLook;

namespace
{

constexpr int kMachines = 1000, kCommands = 100, kJobs = 200;

class LargeFleet
{
public:
    static std::string id(int n)
    {
        char s[33];
        std::snprintf(s, sizeof s, "%032x", n + 1);
        return s;
    }

    static Json machine(int n, const std::string& seen)
    {
        const bool bad = n % 10 == 0;
        Json products = Json::Array{};

        for (const char* p : { "alpha", "beta", "gamma" })
        {
            products.push(Json()
                              .set("product", p)
                              .set("installed", n % 4 ? "2.0.0" : "1.9.0")
                              .set("channel", "stable")
                              .set("install_mode", "auto"));
        }

        return Json()
            .set("id", id(n))
            .set("label", "Host " + std::to_string(n))
            .set("hostname", "host" + std::to_string(n) + ".example")
            .set("platform", n % 2 ? "macos-arm64" : "windows-x64")
            .set("agent", "1.2.0")
            .set("presence", n % 25 ? "Online" : "Offline")
            .set("last_seen", seen)
            .set("interval_minutes", 240)
            .set("host_groups", Json(Json::Array{ Json("group" + std::to_string(n % 12)) }))
            .set("tags", Json(Json::Array{ Json("tag" + std::to_string(n % 30)) }))
            .set("note", "")
            .set("products", std::move(products))
            .set("compliance", Json()
                                   .set("fail", bad ? 2 : 0)
                                   .set("pass", bad ? 28 : 30)
                                   .set("unknown", 0)
                                   .set("excepted", 0)
                                   .set("rate", bad ? 0.93 : 1.0));
    }

    static Json machines(const std::string& seen)
    {
        Json all = Json::Array{};

        for (int n = 0; n < kMachines; ++n)
        {
            all.push(machine(n, seen));
        }

        return Json().set("machines", std::move(all));
    }

    static Json commands()
    {
        Json all = Json::Array{};

        for (int n = 0; n < kCommands; ++n)
        {
            Json targets = Json::Object{};

            if (n % 2)
            {
                targets.set("all", true);
            }
            else
            {
                Json some = Json::Array{};

                for (int m = 0; m < 200; ++m)
                {
                    some.push(id(m));
                }

                targets.set("machines", std::move(some));
            }

            all.push(Json()
                         .set("id", "cmd-" + std::to_string(n))
                         .set("serial", kCommands - n)
                         .set("account", "a")
                         .set("action", "install")
                         .set("product", "alpha")
                         .set("version", "2.0.0")
                         .set("received", "2026-12-20T10:00:00Z")
                         .set("expires", "2027-12-20T10:00:00Z")
                         .set("expired", n >= 20)
                         .set("targets", std::move(targets))
                         .set("applied", 100)
                         .set("failed", 0)
                         .set("refused", 0)
                         .set("running", 0)
                         .set("open", 0));
        }

        return Json().set("commands", std::move(all));
    }

    static Json jobs()
    {
        Json all = Json::Array{};

        for (int n = 0; n < kJobs; ++n)
        {
            all.push(Json()
                         .set("command", "cmd-" + std::to_string(n % 100))
                         .set("machine", id(n))
                         .set("action", "run-script")
                         .set("subject", "")
                         .set("sent", "2026-12-20T10:00:00Z")
                         .set("updated", "2026-12-20T10:01:00Z")
                         .set("outcome", "applied")
                         .set("code", "")
                         .set("final", true)
                         .set("exit_code", 0)
                         .set("bytes", 10));
        }

        return Json().set("jobs", std::move(all));
    }

    static Json enrolment()
    {
        Json all = Json::Array{};

        const std::string key = Crypto::toBase64(Crypto::generateKeyPair().publicKey);
        for (int n = 0; n < kMachines; ++n)
        {
            all.push(Json()
                         .set("machine", id(n))
                         .set("access", "open")
                         .set("enrolled", "2026-12-01T10:00:00Z")
                         .set("key", key));
        }

        return Json().set("machines", std::move(all)).set("codes", Json(Json::Array{}));
    }
};

struct World
{
    std::map<std::string, std::string> answers;
    std::map<std::string, int> asked; // by path without its query; under the server's lock
    std::atomic<int> requests = 0, details = 0;
    std::atomic<bool> down = false; // it answers, but with a problem
    test::TestHttpServer server;
    QtFleetClient client;
    ConsoleCore core{ &client };
    std::unique_ptr<FleetWindow> made;

    World()
        : server(
              [this](const auto& c, const test::TestHttpServer::Request& r)
              {
                  answer(c, r);
              })
    {
        keys::KeyRing::use(
            std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        answers["/admin/machines"] = LargeFleet::machines("2026-12-25T10:00:00Z").dump();
        answers["/admin/commands"] = LargeFleet::commands().dump();
        answers["/admin/jobs"] = LargeFleet::jobs().dump();
        answers["/admin/enrolment"] = LargeFleet::enrolment().dump();
        answers["/admin/compliance"] = R"({"machines":1000,"rules":[]})";
        answers["/admin/fleet"] = R"({"products":[]})";
        answers["/admin/rules"] = R"({"rules":[]})";
        REQUIRE(server.start());
        made = std::make_unique<FleetWindow>(&core);
        made->show();
        REQUIRE(client.setServer(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.port())), "admin").isEmpty());
        core.session()->useSharedToken(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.port())), "admin");
        client.refresh();
        UPDRAFT_TRY_COMPARE(desk()->machines()->total(), kMachines, 60000);
        core.joinDesk()->load();
        UPDRAFT_TRY_COMPARE(int(core.joinDesk()->machines().size()), kMachines, 60000);
        rest();
    }

    void answer(const std::shared_ptr<test::TestHttpServer::Connection>& c, const test::TestHttpServer::Request& r)
    {
        const std::string path = r.target.substr(0, r.target.find('?'));
        ++requests;
        ++asked[path];

        if (path.starts_with("/admin/machines/"))
        {
            ++details;
        }

        const auto it = answers.find(path);
        std::string body = it == answers.end() ? "{}" : it->second;

        if (path.starts_with("/admin/machines/"))
        {
            body = Json()
                       .set("id", path.substr(16))
                       .set("facts", Json(Json::Object{}))
                       .set("findings", Json(Json::Array{}))
                       .dump();
        }

        const int status = path == "/admin/live" ? 404 : down ? 503 : 200;

        if (const auto where = r.target.find("?where="); where != std::string::npos)
        {
            body =
                Json()
                    .set("where",
                         QUrl::fromPercentEncoding(QByteArray::fromStdString(r.target.substr(where + 7))).toStdString())
                    .set("machines", Json(Json::Array{ Json().set("id", LargeFleet::id(3)) }))
                    .dump();
        }

        c->write(test::TestHttpServer::statusLine(status) + "Content-Type: application/json\r\nContent-Length: " +
                 std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
        c->close();
    }

    ConsoleDesk* desk() const { return made->desk(); }

    MachinesDesk* machines() const { return desk()->machines(); }

    // Until nothing more is asked for.
    void rest() const
    {
        for (int before = -1; before != requests;)
        {
            before = requests;
            test::Wait::wait(400);
        }
    }

    // Converted lists while `what` runs, and how long it held the window up.
    int cost(const char* name, const std::function<void()>& what) const
    {
        const auto before = client.converted();
        QElapsedTimer t;
        t.start();
        what();
        QuickLook::settle();
        const int n = int(client.converted() - before);

        if (qEnvironmentVariableIsSet("UPDRAFT_TIMES"))
        {
            std::printf("%-34s %6lld ms  %5d conversions\n", name, static_cast<long long>(t.elapsed()), n);
        }

        std::fflush(stdout);
        return n;
    }
};

} // namespace

class TstLargeFleet : public QObject
{
public:
    void whatARefreshCosts()
    {
        World w;
        CHECK(w.cost("machines come, nothing else",
                     [&]
                     {
                         emit w.client.machinesChanged();
                     }) <= 1);
        CHECK(w.cost("commands come, nothing else",
                     [&]
                     {
                         emit w.client.commandsChanged();
                     }) <= 1);
        w.desk()->setPlace(ConsoleDesk::Machines);
        w.rest();
        CHECK(w.cost("machines come, on Machines",
                     [&]
                     {
                         emit w.client.machinesChanged();
                     }) <= 1);
        w.desk()->setPlace(ConsoleDesk::Scripts);
        w.rest();
        CHECK(w.cost("machines come, on Scripts",
                     [&]
                     {
                         emit w.client.machinesChanged();
                     }) <= 1);
        CHECK(w.cost("all four lists, asked for",
                     [&]
                     {
                         w.client.refresh();
                         w.rest();
                     }) <= 4);
    }

    void whatAPersonDoesCosts()
    {
        World w;
        w.desk()->setPlace(ConsoleDesk::Machines);
        w.rest();
        auto* m = w.machines();
        CHECK(w.cost("search: one letter",
                     [&]
                     {
                         m->setSearch("h");
                     }) == 0);
        CHECK(w.cost("search: a name",
                     [&]
                     {
                         m->setSearch("99 Host");
                     }) == 0); // both words, in any order
        CHECK(m->list()->count() == 19);
        CHECK(w.cost("search: cleared",
                     [&]
                     {
                         m->setSearch({});
                     }) == 0);
        CHECK(w.cost("select all",
                     [&]
                     {
                         m->list()->chooseAll();
                     }) == 0);
        CHECK(m->chosen() == kMachines);
        CHECK(w.cost("machines come, all selected",
                     [&]
                     {
                         emit w.client.machinesChanged();
                     }) <= 1);
        w.cost("select none",
               [&]
               {
                   m->list()->clear();
               });
        CHECK(w.cost("sort",
                     [&]
                     {
                         m->sortBy(MachinesDesk::Compliance);
                     }) == 0);
    }

    // The arrows go on from the selected row, also from one that is scrolled out of view and so has no item.
    void theKeysGoOnFromTheSelectedRow()
    {
        World w;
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
        CHECK(key(Qt::Key_End) == kCommands - 1);
        CHECK(key(Qt::Key_Down) == kCommands - 1);
        const int up = key(Qt::Key_PageUp);
        CHECK((up < kCommands - 5 && up > kCommands - 40));
        CHECK(key(Qt::Key_PageDown) == kCommands - 1);
        CHECK(key(Qt::Key_Home) == 0);
    }

    // Rushing through the list asks about the machine one stops at, and a refresh that brings nothing new asks nothing again.
    void oneMachineIsNotAskedAboutAgainAndAgain()
    {
        World w;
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

    // The server had a problem and is back with the same machines: what says that it is old goes, without anybody asking.
    void whatIsOldIsAskedForAgain()
    {
        World w;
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
        World w;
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
        World w;
        TargetModel t;
        t.setMachines(w.client.machines());
        t.setKind(TargetModel::Chosen);
        w.cost("send: tick all",
               [&]
               {
                   t.tickShown();
               });
        CHECK(t.ticked() == kMachines);
        w.cost("send: a letter",
               [&]
               {
                   t.setSearch("h");
               });
        w.cost("send: machines come",
               [&]
               {
                   t.setMachines(w.client.machines());
               });
        w.cost("send: untick all",
               [&]
               {
                   t.tickShown();
               });
        CHECK(t.ticked() == 0);
    }

    void otherRulesAreAskedAbout()
    {
        World w;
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

    // Whoever is in a named group and named as well counts once; a machine nobody knows any more still counts as one that was asked.
    void howManyACommandIsFor()
    {
        World w;
        const auto n = [&](const char* id, const char* targets)
        {
            return w.core.resultsDesk()->targeted(
                { { "id", id }, { "targets", QJsonDocument::fromJson(targets).object() } });
        };

        CHECK(n("a", R"({"all":true})") == kMachines);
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
        QObject::connect(&t, &LiveTimer::timeout, &t,
                         [&]
                         {
                             ++ticks;
                         });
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
