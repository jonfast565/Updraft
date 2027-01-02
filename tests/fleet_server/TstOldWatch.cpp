#include "../../libs/fleet_server/src/LiveChannelAsks.h"
#include "OldPc.h"
#include "OrdersBench.h"
#include "support/Test.h"
#include "support/Wait.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/Watch.h"

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <set>
#include <string>
#include <thread>

// An old computer hears within seconds that something waits for it, and isn't a burden when nothing does.

using namespace updraft;
using base::Json;
using fleet::Command;
using fleet::CommandAction;
using legacy::Cli;
using legacy::Watch;
using test::OldPc;

class TstOldWatch
{
    // A client that stays open, as its window does.
    struct Bench : test::OrdersBench
    {
        OldPc pc;
        Cli cli;
        Watch watch;
        int checks = 0;

        explicit Bench(const Json& more = Json::Object{})
            : pc(*this, "OLDPC", code(), more),
              cli(pc.m, pc.folder),
              watch(pc.m, cli)
        {
            REQUIRE(watch.wants());
            check();
            REQUIRE_MESSAGE(cli.error().empty(), cli.error());
            machine = this->OldBench::machine().machine;
        }

        void check()
        {
            cli.run({ "check" });
            watch.checked();
            ++checks;
        }

        void pass(std::int64_t seconds)
        {
            pc.m.uptime += seconds;
            pc.m.time += std::chrono::seconds(seconds);
        }

        bool wantsAfter(std::int64_t seconds)
        {
            pass(seconds);
            return watch.wants();
        }

        // How often it asked in that time, looking every second; it checks whenever it wants to.
        int asks(int seconds)
        {
            const std::size_t before = tries();

            for (int i = 0; i < seconds; ++i)
            {
                if (wantsAfter(1))
                {
                    check();
                }
            }

            return int(tries() - before);
        }

        void count()
        {
            const auto connect = pc.m.onConnect;

            pc.m.onConnect = [this, connect](const std::string& server, int port, std::string* why)
            {
                refused += away ? 1 : 0;
                return away ? nullptr : connect(server, port, why);
            };
        }

        // Requests share a connection, so they are counted by what went over it; one that got none counts, too.
        std::size_t tries() const
        {
            std::size_t n = refused;

            for (const std::string post = "POST /v1/old "; const std::string& text : { pc.line })
            {
                for (std::size_t at = text.find(post); at != std::string::npos; at = text.find(post, at + 1))
                {
                    ++n;
                }
            }

            return n;
        }

        std::size_t refused = 0;
        bool away = false;
    };

    static void measure(test::OrdersBench& bench, const std::string& platform)
    {
        std::this_thread::sleep_for(std::chrono::seconds(20)); // its first check has to end

        for (int i = 0; i < 5; ++i)
        {
            const std::string id = bench.send(bench.command(CommandAction::CheckNow));
            const auto began = std::chrono::steady_clock::now();

            const auto isDone = [&]
            {
                return bench.result(id).starts_with("applied");
            };

            CHECK_MESSAGE(test::Wait::waitFor(isDone, 60000), platform);

            const std::chrono::duration<double> took = std::chrono::steady_clock::now() - began;

            std::cerr << platform << ": " << took.count() << " s, " << bench.result(id) << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(3000 + i * 700)); // not in step with it
        }
    }

public:
    void aRequestIsTakenWithinSeconds()
    {
        Bench bench;

        REQUIRE(!bench.wantsAfter(1)); // not yet
        REQUIRE(!bench.wantsAfter(Watch::kOften));

        const std::string id = bench.send(bench.command(CommandAction::CheckNow));

        REQUIRE(bench.wantsAfter(Watch::kOften));
        bench.check();
        REQUIRE_MESSAGE(base::Text::contains(bench.result(id), "applied"), bench.result(id));
        REQUIRE(!bench.wantsAfter(Watch::kOften)); // it has it
        REQUIRE(!bench.wantsAfter(Watch::kOften));
    }

    void soAreSettingsAndReleases()
    {
        Bench bench;

        bench.set(*Json::parse(R"({"report.telemetry":false})"));
        REQUIRE(bench.wantsAfter(Watch::kOften));
        bench.check();
        REQUIRE(!bench.wantsAfter(Watch::kOften));

        REQUIRE(bench.change(bench.promote("1.0.1")).status == 200);

        bool wants = false; // the server looks at its folder now and then

        for (int i = 0; i < 100 && !wants; ++i)
        {
            test::Wait::wait(100);
            wants = bench.wantsAfter(Watch::kOften);
        }

        REQUIRE(wants);
        bench.check();
        REQUIRE(!bench.wantsAfter(Watch::kOften));
    }

    // The console says that it gets a request at once.
    void theConsoleKnowsThatItAsks()
    {
        Bench bench;

        const auto line = [&bench]
        {
            return bench.s->call("GET", "/admin/machines", bench.admin).body["machines"][0]["live"].asString();
        };

        UPDRAFT_COMPARE(line(), std::string());
        REQUIRE(!bench.wantsAfter(Watch::kOften));
        UPDRAFT_COMPARE(line(), std::string("poll"));
    }

    void asksOnlyWhereItMay()
    {
        for (const char* report : { R"({"live":false,"commands":true})", R"({"commands":false})" })
        {
            Bench bench;
            Json own = *Json::parse(bench.pc.config());
            Json its = *Json::parse(report);

            REQUIRE(base::Fs::writeFileAtomic(bench.pc.folder + "/config.jsn",
                                              own.set("report", its.set("url", bench.url())).dump()));
            bench.check();
            bench.count();
            UPDRAFT_COMPARE(bench.asks(60), 0);
            REQUIRE(bench.wantsAfter(Watch::kHour)); // that is its own
        }
    }

    static constexpr int kLineUnused = 60; // seconds after which a client makes a new connection

    void aServerThatIsAwayIsAskedLessOften()
    {
        Bench bench;

        bench.count();

        const int often = bench.asks(60);

        REQUIRE_MESSAGE((often >= 20 && often <= 30), often);
        bench.away = true;
        bench.pass(kLineUnused); // the one that is open would still serve
        bench.asks(600);         // gets used to it
        REQUIRE(bench.asks(900) <= 4);
        bench.away = false;
        bench.asks(int(Watch::kSeldom) + 1);
        REQUIRE(bench.asks(60) >= 20);
    }

    // Whoever wants to do something here doesn't wait for the server.
    void somebodyHereGoesFirst()
    {
        Bench bench;
        int asked = 0;

        const auto stop = [&asked]
        {
            return ++asked < 1;
        };

        const std::string id = bench.send(bench.command(CommandAction::CheckNow));

        bench.pass(kLineUnused);

        bench.pc.m.onConnect = [&bench](const std::string&, int, std::string* why) -> std::unique_ptr<legacy::Stream>
        {
            REQUIRE(!bench.pc.m.goesOn());

            *why = "given up";

            return nullptr;
        };

        REQUIRE(!bench.watch.wants(stop));
        UPDRAFT_COMPARE(asked, 1);
        UPDRAFT_COMPARE(bench.result(id), std::string("nothing"));
    }

    // A command that this computer doesn't know of stays with the server; it must not check every two seconds for it.
    void whatItCannotTakeIsNoReasonToCheckForEver()
    {
        Bench bench;

        bench.send(bench.command(CommandAction::CheckNow));
        REQUIRE(bench.wantsAfter(Watch::kOften));
        bench.watch.checked(); // the check got nowhere

        int wanted = 0;

        for (int i = 0; i < 600; ++i)
        {
            if (bench.wantsAfter(1))
            {
                ++wanted;
                bench.watch.checked();
            }
        }

        REQUIRE_MESSAGE((wanted >= 2 && wanted <= 4), wanted);
    }

    // The window's check and the service that watches are two programs with one key.
    void twoProgramsAreNotTwoComputers()
    {
        Bench bench;

        for (int i = 0; i < 3; ++i)
        {
            REQUIRE(bench.pc.run() == Cli::Ok);
            REQUIRE(bench.pc.run() == Cli::Ok);
            bench.cli.refresh();
            REQUIRE(!bench.wantsAfter(Watch::kOften));
        }

        REQUIRE(bench.pc.run() == Cli::Ok);
        REQUIRE_MESSAGE(bench.pc.view.trouble.empty(), bench.pc.view.trouble);
        UPDRAFT_COMPARE(bench.machines()[0]["access"].asString(), std::string("open"));
    }

    void aProgramThatEndsGoesOnWhereItWas()
    {
        Bench bench;

        bench.send(bench.command(CommandAction::CheckNow));
        REQUIRE(bench.wantsAfter(Watch::kOften)); // this leads to a check that settles nothing

        const auto next = [&bench](const std::string& told)
        {
            Watch watch(bench.pc.m, bench.cli);

            watch.goOnFrom(told);
            watch.checked();
            bench.pass(Watch::kOften);
            return watch.wants();
        };

        const std::string told = bench.watch.told();

        REQUIRE(!next(told)); // the same again is no news
        REQUIRE(next(""));
        REQUIRE(next("nonsense"));
        bench.pass(70);
        REQUIRE(next(told));
    }

    void aSlowComputerAsksLessOften()
    {
        const auto pause = [](std::int64_t signing, std::int64_t again = 2)
        {
            return Watch::pauseAfter(
            {
                .end = legacy::Waiting::End::Answered,
                .again = again,
                .signing = signing
            });
        };

        UPDRAFT_COMPARE(pause(0), std::int64_t(2));
        UPDRAFT_COMPARE(pause(120), std::int64_t(2)); // more than a blink, and still no reason to wait
        UPDRAFT_COMPARE(pause(1000), std::int64_t(20));
        UPDRAFT_COMPARE(pause(30000), Watch::kSeldom);
        UPDRAFT_COMPARE(pause(0, 9), std::int64_t(9)); // the server has many
    }

    // Windows' clock starts again after 49 days.
    void aClockThatStartsAgainStopsNothing()
    {
        Bench bench;

        bench.pass(40 * 24 * Watch::kHour);
        bench.check();
        bench.pc.m.uptime = 5;
        REQUIRE(bench.watch.wants());
        bench.check();
        REQUIRE(!bench.wantsAfter(Watch::kOften));
        bench.send(bench.command(CommandAction::CheckNow));
        REQUIRE(bench.wantsAfter(Watch::kOften));
    }

    // Real programs, on this Mac or in emulators, and how long a request takes until it is done.
    // UPDRAFT_WATCH=<folder>: the settings for each address in UPDRAFT_WATCH_FROM ("http://127.0.0.1 http://10.0.2.2")
    // are put there as
    // 0.jsn, 1.jsn ..., and whoever runs this starts a program with each.
    void realProgramsWatch()
    {
        const char* folder = std::getenv("UPDRAFT_WATCH");
        const char* from = std::getenv("UPDRAFT_WATCH_FROM");

        if (!folder || !from)
        {
            return;
        }

        test::OrdersBench bench;
        const std::string port = ":" + std::to_string(bench.s->server().oldClientsPort());
        const auto places = base::Text::split(from, ' ');

        for (std::size_t i = 0; i < places.size(); ++i)
        {
            const std::string server = std::string(places[i]) + port;
            const Json config = Json()
                                    .set("root_certificate", base::Crypto::toBase64(bench.fleet.root.front().der()))
                                    .set("source", Json().set("url", server + "/updates"))
                                    .set("report", Json().set("url", server).set("commands", true))
                                    .set("enroll_code", bench.code(true))
                                    .set("proxy", "none");

            REQUIRE(base::Fs::writeFileAtomic(std::string(folder) + "/" + std::to_string(i) + ".jsn", config.dump()));
        }

        std::set<std::string> tried;

        const auto oneMore = [&]
        {
            const Json list = bench.s->call("GET", "/admin/machines", bench.admin).body["machines"];
            for (const Json& m : list.array())
            {
                if (tried.insert(m["id"].asString()).second)
                {
                    bench.machine = m["id"].asString();
                    measure(bench, m["platform"].asString());
                }
            }

            return tried.size() >= places.size();
        };

        CHECK(test::Wait::waitFor(oneMore, 600000));
    }

    void theMoreAskTheLessOftenEach()
    {
        LiveChannelAsks asks;
        const base::TimePoint now = base::Time::now();

        UPDRAFT_COMPARE(asks.take("a", now).count(), 2);
        REQUIRE((asks.has("a", now + std::chrono::seconds(10)) && !asks.has("a", now + std::chrono::minutes(1))));
        REQUIRE(!asks.has("b", now));

        for (int i = 0; i < 1000; ++i)
        {
            asks.take("m" + std::to_string(i), now);
        }

        UPDRAFT_COMPARE(asks.take("a", now).count(), 41);

        // a slow one asks every five minutes, and is there all the same
        asks.take("a", now + std::chrono::minutes(5));
        REQUIRE(asks.has("a", now + std::chrono::minutes(10)));
        REQUIRE(!asks.has("a", now + std::chrono::minutes(17)));

        UPDRAFT_COMPARE(asks.take("c", now + std::chrono::minutes(20)).count(), 2); // the others are gone
    }
};

UPDRAFT_CASE(TstOldWatch, aRequestIsTakenWithinSeconds)
UPDRAFT_CASE(TstOldWatch, soAreSettingsAndReleases)
UPDRAFT_CASE(TstOldWatch, theConsoleKnowsThatItAsks)
UPDRAFT_CASE(TstOldWatch, asksOnlyWhereItMay)
UPDRAFT_CASE(TstOldWatch, aServerThatIsAwayIsAskedLessOften)
UPDRAFT_CASE(TstOldWatch, somebodyHereGoesFirst)
UPDRAFT_CASE(TstOldWatch, whatItCannotTakeIsNoReasonToCheckForEver)
UPDRAFT_CASE(TstOldWatch, twoProgramsAreNotTwoComputers)
UPDRAFT_CASE(TstOldWatch, aProgramThatEndsGoesOnWhereItWas)
UPDRAFT_CASE(TstOldWatch, aSlowComputerAsksLessOften)
UPDRAFT_CASE(TstOldWatch, aClockThatStartsAgainStopsNothing)
UPDRAFT_CASE(TstOldWatch, realProgramsWatch)
UPDRAFT_CASE(TstOldWatch, theMoreAskTheLessOftenEach)
