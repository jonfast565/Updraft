// Ageing data out of the fleet server: what goes, what never does, in which batches, and what the admin API says about
// it afterwards. Each case runs on SQLite, and on PostgreSQL when UPDRAFT_TEST_PG_URL is set.
#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "../../apps/updraft-fleet-server/HousekeepingOptions.h"
#include "Store.h"
#include "StoreFixture.h"
#include "support/Fetch.h"
#include "support/TempDir.h"
#include "support/TestMachines.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/db/Transaction.h"
#include "updraft/fleet/TaskRun.h"

#include <cstdio>
#include <filesystem>

using namespace updraft;
using base::Json;
using fleet::CommandAction;
using test::limits;
using test::Store;

class TstRetention
{
public:
    // Never set, or set to 0: a sweep touches nothing, however old it is.
    void nothingIsRemovedByDefault()
    {
        for (const std::string& url : Store::urls())
        {
            for (RetentionPolicy p : { RetentionPolicy{}, limits(0, 0, 0, 0, 0) })
            {
                p.changesDays = p.helpDays = 0; // they have a limit of their own: tst_changes, tst_help
                Store s(url, p);
                fill(s);
                s.script("unanswered", 3, 90);
                s.script("unfinished", 4, 90);
                s.result("unfinished", "applied", "started", false, 90);
                s.output("unfinished", 1, "x", 90);
                const auto before = everything(s);
                UPDRAFT_COMPARE(s.sweep(), 1);
                REQUIRE(everything(s) == before);
                REQUIRE(!s.retention->counts().any());
            }
        }
    }

    void everyKindAgesOutByItsOwnLimit()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url, limits(30, 60, 40, 50));
            fill(s);
            s.audit->read("script-read", "old", {}, s.daysAgo(51));
            s.audit->read("script-read", "young", {}, s.daysAgo(49));
            s.sweep();
            REQUIRE(!s.has("old"));
            REQUIRE(!s.hasOutput("old"));
            UPDRAFT_COMPARE(s.count("SELECT COUNT(*) FROM command_results WHERE command = 'old'"), std::int64_t(0));
            UPDRAFT_COMPARE(s.rows("install_logs"), std::int64_t(0));
            UPDRAFT_COMPARE(s.rows("server_audit"), std::int64_t(1));
            UPDRAFT_COMPARE(s.rows("reports"), std::int64_t(1)); // the newest one of its machine
            const Retention::Counts& c = s.retention->counts();
            UPDRAFT_COMPARE(c.outputs, std::int64_t(2));
            UPDRAFT_COMPARE(c.outputBytes, std::int64_t(6));
            UPDRAFT_COMPARE(c.commands, std::int64_t(1));
            UPDRAFT_COMPARE(c.results, std::int64_t(1));
            UPDRAFT_COMPARE(c.installs, std::int64_t(1));
            UPDRAFT_COMPARE(c.reports, std::int64_t(1));
            UPDRAFT_COMPARE(c.audit, std::int64_t(1));
            REQUIRE(s.has("newest"));
        }
    }

    // A script with times of its own stays while it still runs somewhere; each run ages by itself, output and result.
    void aScheduledScriptStaysWhileItsRunsAge()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url, limits(30, {}, 30));
            fleet::Command c = Store::command("task", 1, CommandAction::RunScript, s.daysAgo(90));
            c.schedule.emplace();
            c.schedule->name = "Clean up";
            c.schedule->kind = fleet::TaskSchedule::Kind::Every;
            c.schedule->until = s.daysAgo(-5);
            s.push(c, s.daysAgo(90));
            s.result("task", "applied", "scheduled", true, 90);
            const std::string old = fleet::TaskRun::id("task", s.daysAgo(60));
            const std::string young = fleet::TaskRun::id("task", s.daysAgo(2));

            for (const auto& [id, days] : { std::pair{ old, 60 }, std::pair{ young, 2 } })
            {
                s.output(id, 1, "x", days);
                s.result(id, "applied", "", true, days);
            }

            s.script("newest", 2, 1);
            s.sweep();
            REQUIRE(s.has("task"));
            REQUIRE(!s.hasOutput(old));
            REQUIRE(s.hasOutput(young));
            UPDRAFT_COMPARE(s.count("SELECT COUNT(*) FROM command_results WHERE command = ?", { old }),
                            std::int64_t(0));
            UPDRAFT_COMPARE((*s.queue->runs("task", {}))["runs"].size(), std::size_t(1));
            UPDRAFT_COMPARE(s.queue->jobs(Store::kMachine)["jobs"][0]["task"].asString(), std::string("task"));
            s.now += std::chrono::days(40);
            s.sweep();
            REQUIRE(!s.has("task"));
            UPDRAFT_COMPARE(s.count("SELECT COUNT(*) FROM command_results WHERE command = ?", { young }),
                            std::int64_t(0));
        }
    }

    // One day under the limit stays; the limit counts from the last thing that happened, not the first.
    void agesCountFromTheLastChange()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url, limits(30, {}, 30));
            s.script("late", 1, 90);
            s.output("late", 1, "one", 80);
            s.output("late", 2, "two", 29);
            s.result("late", "applied", "", true, 29);
            s.script("newest", 2, 1);
            s.sweep();
            REQUIRE(s.has("late"));
            UPDRAFT_COMPARE(s.count("SELECT COUNT(*) FROM command_output"),
                            std::int64_t(2)); // a log goes whole or not at all
        }
    }

    void commandsStillNeededStay()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url, limits(30, 30, 30));
            const auto month = std::chrono::hours(24 * 30);
            s.push(Store::command("not-expired", 1, CommandAction::CheckNow, s.daysAgo(29), month), s.daysAgo(29));
            s.push(Store::command("expired-lately", 2, CommandAction::CheckNow, s.daysAgo(45), month),
                   s.daysAgo(45)); // 15 days ago
            s.script("result-lately", 3, 90);
            s.result("result-lately", "applied", "started", false, 29);
            s.script("output-lately", 4, 90);
            s.result("output-lately", "applied", "started", false, 90);
            s.output("output-lately", 1, "x", 29);
            s.push(Store::command("install-lately", 5, CommandAction::Install, s.daysAgo(90)), s.daysAgo(90));
            s.install("install-lately", "running", 29);
            s.script("highest-serial", 6, 90);
            s.sweep();

            for (const char* id :
            {
                "not-expired", "expired-lately", "result-lately", "output-lately", "install-lately", "highest-serial"
            })
            {
                REQUIRE_MESSAGE(s.has(id), id);
            }

            REQUIRE(s.hasOutput("output-lately"));
        }
    }

    // Expired and silent for the whole age: gone, however it ended or did not, and the tombstone says how many never
    // finished.
    void silentCommandsAgeOutUnfinished()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url, limits({}, {}, 30));
            s.script("never-answered", 1, 90); // names one machine
            fleet::Command everyone = Store::command("everyone-silent", 2, CommandAction::CheckNow, s.daysAgo(90));
            everyone.machines.clear();
            everyone.allMachines = true;
            s.push(everyone, s.daysAgo(90));
            s.script("one-of-two", 3, 90);
            s.result("one-of-two", "applied", "", true, 90);
            s.result("one-of-two", "applied", "queued", false, 90, Store::kOther);
            s.push(Store::command("installing", 4, CommandAction::Install, s.daysAgo(90)), s.daysAgo(90));
            s.result("installing", "applied", "", false, 90);
            s.install("installing", "running", 90);
            s.push(Store::command("installed", 5, CommandAction::Install, s.daysAgo(90)), s.daysAgo(90));
            s.result("installed", "applied", "", false, 90);
            s.install("installed", "succeeded", 90);
            s.push(Store::command("old-agent", 6, CommandAction::Pause, s.daysAgo(90)), s.daysAgo(90));
            s.result("old-agent", "applied", "", false, 90);
            s.script("refused", 7, 90);
            s.result("refused", "refused", "scripts-off", false, 90);
            s.script("newest", 8, 1);
            s.sweep();
            UPDRAFT_COMPARE(s.rows("commands"), std::int64_t(1)); // so they no longer count towards the 500
            const auto text = [&](const char* id)
            {
                return s.removed->find(RemovedData::Kind::Command, id, {})->text();
            };

            UPDRAFT_COMPARE(text("never-answered"), std::string("removed after 30 days; no machine ever answered"));
            UPDRAFT_COMPARE((*s.removed->commandAnswer("never-answered"))["removed"]["unfinished"].asInt(),
                            std::int64_t(1));
            UPDRAFT_COMPARE(text("everyone-silent"), std::string("removed after 30 days; no machine ever answered"));
            UPDRAFT_COMPARE(text("one-of-two"), std::string("removed after 30 days; 1 machine never finished"));
            UPDRAFT_COMPARE(text("installing"), std::string("removed after 30 days; 1 machine never finished"));

            for (const char* id : { "installed", "old-agent", "refused" })
            {
                UPDRAFT_COMPARE(text(id), std::string("removed after 30 days"));
            }
        }
    }

    // The cap never takes text of work that has not ended, and says when it cannot be met.
    void theCapLeavesUnfinishedOutput()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url, limits({}, {}, {}, {}, 1));
            unfinished(s, 90);
            s.output("nobodys-yet", 1, "new", 0);
            s.sweep();

            for (const char* id : { "running", "no-result-yet", "log-running", "nobodys-yet" })
            {
                REQUIRE_MESSAGE(s.hasOutput(id), id);
            }

            REQUIRE(!s.hasOutput("done"));
            REQUIRE(!s.hasOutput("nobodys"));
            UPDRAFT_COMPARE(s.retention->counts().overCapBytes, std::int64_t(11 + 5 + 9 + 3 - 1)); // said, not hidden
        }
    }

    void abandonedOutputAgesOutOnceItsCommandExpired()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url, limits(10));
            unfinished(s, 90);
            const auto month = std::chrono::hours(24 * 30);
            s.push(Store::command("valid", 10, CommandAction::RunScript, s.daysAgo(20), month),
                   s.daysAgo(20)); // silent, but not expired
            s.result("valid", "applied", "started", false, 20);
            s.output("valid", 1, "x", 20);
            s.script("spoke-lately", 11, 90);
            s.result("spoke-lately", "applied", "started", false, 9);
            s.output("spoke-lately", 1, "x", 90);
            s.sweep();

            for (const char* id : { "running", "no-result-yet", "log-running", "done", "nobodys" })
            {
                REQUIRE_MESSAGE(!s.hasOutput(id), id);
            }

            for (const char* id : { "valid", "spoke-lately" })
            {
                REQUIRE_MESSAGE(s.hasOutput(id), id);
            }

            REQUIRE(s.has("running")); // only the text: commands have their own limit
            Json page = *s.queue->output("running", Store::kMachine, 0);
            REQUIRE(!page["final"].asBool());
            s.removed->annotateOutput("running", Store::kMachine, &page);
            REQUIRE(page["final"].asBool()); // nobody should wait for the rest
            UPDRAFT_COMPARE(fleet::Removed::fromJson(page["removed"])->text(),
                            std::string("removed after 10 days; 1 machine never finished"));
        }
    }

    // A pause lasts up to 24 hours and prints nothing, so with the shortest age it must not pass for silence.
    void aPausedJobIsNeverTakenForAbandoned()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url, limits(1, 30, 30));
            s.script("paused", 1, 3);
            s.output("paused", 1, "before the pause", 3);
            s.result("paused", "applied", "paused", false, 2);
            s.script("newest", 2, 1);
            const auto at = [&](std::chrono::hours after)
            {
                const auto t = s.daysAgo(2) + after;
                while (s.retention->step(t))
                {
                }
            };

            for (int h : { 1, 23, 24, 25, 36, 47 })
            {
                at(std::chrono::hours(h));
                REQUIRE_MESSAGE(s.hasOutput("paused"), std::to_string(h).c_str());
            }

            REQUIRE(s.has("paused"));
            at(std::chrono::hours(49)); // no pause lasts this long
            REQUIRE(!s.hasOutput("paused"));
        }
    }

    // Keeping output forever means the command it belongs to stays too.
    void aCommandOutlivesItsOutput()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url, limits(0, 10, 10));
            fill(s);
            s.sweep();
            REQUIRE(s.has("old"));
            REQUIRE(s.hasOutput("old"));
            UPDRAFT_COMPARE(s.rows("install_logs"), std::int64_t(1)); // likewise the install log's entry
        }
    }

    void theLatestStateOfEachMachineStays()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url, limits(1, 1, 1, 1, 1));

            for (int i = 0; i < 5; ++i)
            {
                s.job(Store::kMachine, "1.0." + std::to_string(i), "succeeded", 100 - i);
            }

            s.job(Store::kMachine, "2.0.0", "failed", 80);
            s.job(Store::kMachine, "2.0.1", "failed", 79);
            s.job(Store::kOther, "1.0.0", "failed", 100);
            Json state;
            state.set("type", "state")
                .set("machine", Store::kMachine)
                .set("products", Json::Array{ Json().set("product", "acme").set("installed", "1.0.4") });
            s.report(state, 100);
            Json telemetry;
            telemetry.set("type", "telemetry")
                .set("machine", Store::kMachine)
                .set("facts", Json().set("disk.free_gb", 5));
            s.report(telemetry, 100);
            std::string why;
            REQUIRE(s.machines->setRules(Json(Json::Array
            {
                Json()
                    .set("id", "r")
                    .set("title", "t")
                    .set("fact", "disk.free_gb")
                    .set("op", "gt")
                    .set("value", 1)
            }),
                                         &why));
            s.sweep();
            UPDRAFT_COMPARE(s.count("SELECT COUNT(*) FROM reports WHERE machine = ?", { Store::kMachine }),
                            std::int64_t(2));
            UPDRAFT_COMPARE(s.count("SELECT COUNT(*) FROM reports WHERE version IN ('1.0.4', '2.0.1')"),
                            std::int64_t(2)); // its last success and its last report
            UPDRAFT_COMPARE(s.count("SELECT COUNT(*) FROM reports WHERE machine = ?", { Store::kOther }),
                            std::int64_t(1));

            for (const char* t : { "machine_state", "machine_telemetry", "telemetry_history", "rules" })
            {
                UPDRAFT_COMPARE(s.rows(t), std::int64_t(1));
            }
        }
    }

    void theCapRemovesTheOldestFirst()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url, limits({}, {}, {}, {}, 2500));

            for (int i = 1; i <= 5; ++i)
            {
                const std::string id = "job" + std::to_string(i);
                s.script(id, i, 10 - i);
                s.output(id, 1, std::string(1000, 'x'), 10 - i);
                s.result(id, "applied", "", true, 10 - i);
            }

            s.sweep();

            for (const char* id : { "job1", "job2", "job3" })
            {
                REQUIRE_MESSAGE(!s.hasOutput(id), id);
            }

            for (const char* id : { "job4", "job5" })
            {
                REQUIRE_MESSAGE(s.hasOutput(id), id);
            }

            for (int i = 1; i <= 5; ++i)
            {
                REQUIRE(s.has("job" + std::to_string(i))); // only the text goes
            }

            const auto why = s.removed->find(RemovedData::Kind::Output, "job1", Store::kMachine);
            REQUIRE(why);
            UPDRAFT_COMPARE(why->text(), std::string("removed to keep stored output under 2.44 KiB"));
            s.sweep();
            REQUIRE(!s.retention->counts().any()); // under the cap: nothing more to do
        }
    }

    // The cap takes text only. What a rollout is judged by stays, however old and however far over the cap.
    void theCapNeverTakesCommandsResultsOrReports()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url, limits({}, {}, {}, {}, 1));
            fill(s);
            const auto kept = [&]
            {
                return std::vector
                {
                    s.rows("commands"), s.rows("command_results"), s.rows("install_logs"), s.rows("reports")
                };
            };

            const auto before = kept();
            s.sweep();
            UPDRAFT_COMPARE(s.rows("command_output"), std::int64_t(0));
            REQUIRE(kept() == before);
            const Json m = *s.queue->machines("old");
            UPDRAFT_COMPARE(m["machines"][0]["outcome"].asString(), std::string("applied"));
            REQUIRE(m["machines"][0]["final"].asBool());
            REQUIRE(!s.removed->commandAnswer("old")); // the command itself was not removed
        }
    }

    // A removed command is told from one that never was, for a year; then its marker goes too.
    void aRemovedCommandLeavesATombstone()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url, limits(30, {}, 60));
            fill(s);
            s.sweep();
            REQUIRE(!s.has("old"));
            const auto gone = s.removed->commandAnswer("old");
            REQUIRE(gone);
            UPDRAFT_COMPARE((*gone)["removed"]["at"].asString(), base::Time::toIso(s.now));
            UPDRAFT_COMPARE((*gone)["removed"]["days"].asInt(), std::int64_t(60));
            REQUIRE((*gone)["machines"].isArray()); // what an older client reads is there, and empty
            REQUIRE(!s.removed->commandAnswer("never-was"));
            const auto later = [&](int days)
            {
                const auto t = s.now + std::chrono::days(days);
                while (s.retention->step(t))
                {
                }
            };

            later(Retention::kMarkerDays - 1);
            REQUIRE(s.removed->commandAnswer("old"));
            later(Retention::kMarkerDays + 1);
            REQUIRE(!s.removed->commandAnswer("old"));
        }
    }

    void batchesAreSmall()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url, limits(30, 30, 30, 30));
            s.script("big", 1, 90);
            s.result("big", "applied", "", true, 90);
            s.script("newest", 2, 1);

            {
                db::Transaction tx(*s.db); // one commit: the fixture's rows, not the sweep, would take the time

                for (int i = 1; i <= 1050; ++i)
                {
                    REQUIRE(s.db->execute(
                        "INSERT INTO command_output(command, machine, seq, stream, data, size, received) VALUES ('big',?,?,'out','x',1,?)",
                        { Store::kMachine, std::int64_t(i), base::Time::toIso(s.daysAgo(90)) }));
                }

                for (int i = 1; i <= 1200; ++i)
                {
                    REQUIRE(s.db->execute(
                        "INSERT INTO reports(received, machine, product, version, outcome) VALUES (?,?,'acme','1.0.0','succeeded')",
                        { base::Time::toIso(s.daysAgo(90)), Store::kMachine }));
                }

                REQUIRE(tx.commit());
            }

            std::int64_t chunks = s.rows("command_output");
            std::int64_t reports = s.rows("reports");
            int steps = 0;

            for (bool more = true; more;)
            {
                more = s.retention->step(s.now);
                REQUIRE(++steps < 1000);
                const std::int64_t c = s.rows("command_output");
                const std::int64_t r = s.rows("reports");
                REQUIRE(chunks - c <= Retention::kOutputRows);
                REQUIRE(reports - r <= Retention::kRows);

                // a log that is half gone already says so
                if (c < 1050 && c > 0)
                {
                    REQUIRE(s.removed->find(RemovedData::Kind::Output, "big", Store::kMachine));
                }

                chunks = c;
                reports = r;
            }

            REQUIRE(steps >= 9 + 6 + 3);
            UPDRAFT_COMPARE(chunks, std::int64_t(0));
            UPDRAFT_COMPARE(reports, std::int64_t(1));
            UPDRAFT_COMPARE(s.retention->counts().outputs, std::int64_t(1));
        }
    }

    // What no command here ever claimed ages out like the rest.
    void strayRowsDoNotStayForever()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url, limits(30, {}, 30));
            s.output("stray", 1, "x", 20);
            s.result("stray", "applied", "", true, 20);
            s.sweep();
            REQUIRE(s.hasOutput("stray"));

            const auto later = s.now + std::chrono::days(11);
            while (s.retention->step(later))
            {
            }

            REQUIRE(!s.hasOutput("stray"));
            UPDRAFT_COMPARE(s.rows("command_results"), std::int64_t(0));
        }
    }

    // A machine that wakes up after its command was removed: told its reports arrived, so it stops sending them, and
    // nothing comes back.
    void lateReportsForARemovedCommandAreTakenAndNotKept()
    {
        test::TempDir dir;
        const std::string path = dir.filePath("fleet.sqlite");
        std::string envelope;

        {
            Store s("sqlite://" + path);
            s.now = base::Time::now();
            const auto c = Store::command("gone", 1, CommandAction::RunScript, s.daysAgo(90));
            envelope = test::Operators::sign(c, test::Operator("", {}));
            s.push(c, s.daysAgo(90));
            s.result("gone", "applied", "started", false, 90);
            s.push(Store::command("gone-install", 2, CommandAction::Install, s.daysAgo(90)), s.daysAgo(90));
            s.install("gone-install", "running",
                      31); // its entry outlives the command (60 days): the end still belongs to it
            s.script("newest", 3, 1);
        }

        FleetServer::Options o;
        o.dataFile = path;
        o.adminToken = "admin";
        o.retention = limits(30, 60, 30);
        std::string err;

        {
            FleetServer server(o);
            REQUIRE_MESSAGE(server.start(&err), err.c_str());
            updraft::test::TestMachines::of(server);
            const std::string base = "http://127.0.0.1:" + std::to_string(server.port());
            const std::string m = "\"machine\":\"" + Store::kMachine + "\"";
            const auto get = [&](const std::string& p)
            {
                return Json::parse(test::Fetch::run("GET", base + p, "admin").body).value_or(Json());
            };

            UPDRAFT_TRY(base::Text::contains(test::Fetch::run("GET", base + "/admin/audit", "admin").body, "\"sweep\""),
                        10000);
            const std::string body =
                "{" + m + ",\"reports\":[{\"type\":\"command_result\"," + m +
                R"(,"command":"gone","outcome":"applied","code":"","final":true},)" + "{\"type\":\"command_output\"," +
                m + R"(,"command":"gone","seq":7,"stream":"out","data":"late"},)" + "{\"type\":\"install_log\"," + m +
                R"(,"log":"gone","product":"acme","version":"1.2.3","kind":"install","state":"succeeded"},)" +
                "{\"type\":\"install_log\"," + m +
                R"(,"log":"gone-install","product":"acme","version":"1.2.3","kind":"install","state":"succeeded"}]})";
            const auto a = test::Fetch::run("POST", base + "/v1/report", {}, body);
            UPDRAFT_COMPARE(a.status, 200); // any 2xx empties the agent's outbox of these
            const Json answer = Json::parse(a.body).value_or(Json());
            UPDRAFT_COMPARE(answer["accepted"].asInt(), std::int64_t(4));
            UPDRAFT_COMPARE(answer["commands"].size(), std::size_t(0));
            UPDRAFT_COMPARE(get("/admin/commands/gone/machines")["removed"]["unfinished"].asInt(), std::int64_t(1));
            UPDRAFT_COMPARE(get("/admin/machines/" + Store::kMachine + "/installs")["installs"][0]["state"].asString(),
                            std::string("succeeded"));
            UPDRAFT_COMPARE(test::Fetch::run("POST", base + "/admin/commands", "admin", envelope).status,
                            400); // nor by sending it again: it expired
        }

        const auto db = db::Database::open("sqlite://" + path, &err);
        REQUIRE(db);

        for (const char* sql :
        {
            "SELECT COUNT(*) FROM commands WHERE id = 'gone'",
            "SELECT COUNT(*) FROM command_results WHERE command = 'gone'",
            "SELECT COUNT(*) FROM command_output WHERE command = 'gone'",
            "SELECT COUNT(*) FROM install_logs WHERE log = 'gone'"
        })
        {
            REQUIRE_MESSAGE(db->queryRow(sql)->integer(0) == 0, sql);
        }
    }

    // How long one batch holds the database, on a file with far more rows than a small fleet makes. Takes a while, so
    // it runs only with UPDRAFT_SWEEP_TIMING=1; it prints the longest step and checks that the sums use the index.
    void aBatchIsShortOnABigDatabase()
    {
        if (!std::getenv("UPDRAFT_SWEEP_TIMING"))
        {
            UPDRAFT_SKIP("set UPDRAFT_SWEEP_TIMING=1 to time a sweep of a big database");
        }

        test::TempDir dir;
        Store s("sqlite://" + dir.filePath("big.sqlite"));
        const std::string old = base::Time::toIso(s.daysAgo(90));
        const std::string chunk(2000, 'x');

        for (int i = 1; i <= 499; ++i)
        {
            s.push(Store::command("cmd-" + std::to_string(i), i, CommandAction::Install, s.daysAgo(90)), s.daysAgo(90));
        }

        db::Transaction tx(*s.db);

        for (int i = 0; i < 100000; ++i)
        {
            const std::string machine = Store::kMachine + std::to_string(i % 1000),
                              log = i < 49900 ? "cmd-" + std::to_string(1 + i / 100) : "log-" + std::to_string(i);
            REQUIRE(s.db->execute(
                "INSERT INTO install_logs(machine, log, product, version, kind, state, started, updated) VALUES (?,?,'acme','1.0.0','install','succeeded',?,?)",
                { machine, log, old, old }));
            REQUIRE(s.db->execute(
                "INSERT INTO command_results(command, machine, received, outcome, code) VALUES (?,?,?,'applied','')",
                { log, machine, old }));

            for (int seq = 1; seq <= 2; ++seq)
            {
                REQUIRE(s.db->execute(
                    "INSERT INTO command_output(command, machine, seq, stream, data, size, received) VALUES (?,?,?,'out',?,2000,?)",
                    { log, machine, std::int64_t(seq), chunk, old }));
            }

            REQUIRE(s.db->execute(
                "INSERT INTO reports(received, machine, product, version, outcome) VALUES (?,?,'acme','1.0.0','succeeded')",
                { old, machine }));
        }

        REQUIRE(tx.commit());
        const auto start = std::chrono::steady_clock::now();
        s.limit(limits(30, 30, 30, 30, 1024 * 1024));
        const auto ms = [](auto from)
        {
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
        };

        std::printf("indexes made in %.0f ms\n", ms(start));

        for (const char* sql :
             {
                 "SELECT COALESCE(SUM(size), 0) FROM command_output",
                 "SELECT command, machine, SUM(size), MAX(received) FROM command_output GROUP BY command, machine"
             })
        {
            const auto plan = s.db->queryRow(std::string("EXPLAIN QUERY PLAN ") + sql);
            REQUIRE(plan);
            REQUIRE_MESSAGE(base::Text::contains(plan->text(3), "COVERING INDEX idx_output_size"),
                            plan->text(3).c_str());
        }

        std::vector<double> steps;

        for (bool more = true; more;)
        {
            const auto from = std::chrono::steady_clock::now();
            more = s.retention->step(s.now);
            steps.push_back(ms(from));
        }

        REQUIRE_MESSAGE(s.retention->error().empty(), s.retention->error().c_str());
        std::ranges::sort(steps);
        std::printf("%zu steps: median %.1f ms, longest %.1f ms; %s\n", steps.size(), steps[steps.size() / 2],
                    steps.back(), s.retention->counts().toJson().dump().c_str());
        REQUIRE(steps.back() < 2000);
    }

    void aDatabaseErrorEndsTheSweepAndIsNamed()
    {
        Store s("sqlite::memory:", limits({}, 30));
        REQUIRE(s.db->execute("DROP TABLE reports"));

        int steps = 0;
        while (s.retention->step(s.now))
        {
            REQUIRE(++steps < 100);
        }

        REQUIRE(base::Text::contains(s.retention->error(), "reports"));
    }

    // A file this server made gets smaller while it is open; one from before keeps its setting and its rows.
    void aNewSqliteFileShrinksAndAnOldOneIsLeftAlone()
    {
        test::TempDir dir;
        const std::string path = dir.filePath("new.sqlite");

        const std::string old = dir.filePath("old.sqlite");
        {
            std::string err;
            const auto db = db::Database::open("sqlite://" + old, &err);
            REQUIRE(db);
            REQUIRE(db->execute("CREATE TABLE keep (v TEXT)"));
            Retention::prepareStorage(*db);
            UPDRAFT_COMPARE(db->queryRow("PRAGMA auto_vacuum")->integer(0), std::int64_t(0));
        }

        Store s("sqlite://" + path, limits(30));
        UPDRAFT_COMPARE(s.count("PRAGMA auto_vacuum"), std::int64_t(2));
        s.script("big", 1, 90);
        s.result("big", "applied", "", true, 90);

        for (int i = 1; i <= 200; ++i)
        {
            s.output("big", i, std::string(16 * 1024, 'S'), 90);
        }

        REQUIRE(s.db->query("PRAGMA wal_checkpoint(TRUNCATE)"));
        const auto full = std::filesystem::file_size(path);
        REQUIRE(full > 3 * 1024 * 1024);
        const int steps = s.sweep();
        REQUIRE(steps >= 9 + 3); // nine kinds of work, and the pages go back in batches too
        REQUIRE(s.db->query("PRAGMA wal_checkpoint(TRUNCATE)"));
        REQUIRE(std::filesystem::file_size(path) < full / 2);
        REQUIRE(!base::Text::contains(base::Fs::readFile(path, 64 << 20).value_or(std::string(64, 'S')),
                                      std::string(64, 'S'))); // and the text is gone from what is left
        UPDRAFT_COMPARE(s.db->queryRow("PRAGMA integrity_check")->text(0), std::string("ok"));
    }

    void theAdminApiSaysWhatWasRemoved()
    {
        test::TempDir dir;
        const std::string path = dir.filePath("fleet.sqlite");

        {
            Store s("sqlite://" + path);
            s.now = base::Time::now(); // the server sweeps by the real clock
            s.script("gone", 1, 90);
            s.result("gone", "applied", "", true, 90);
            s.script("text-gone", 2, 35);
            s.output("text-gone", 1, "hello", 35);
            s.result("text-gone", "applied", "", true, 35);
            s.install("log1", "succeeded", 35);
            s.output("log1", 1, "unpacking", 35);
            s.install("log-gone", "succeeded", 90);
            s.script("newest", 3, 1);
        }

        FleetServer::Options o;
        o.dataFile = path;
        o.adminToken = "admin";
        o.retention = limits(30, 60, 60);
        FleetServer server(o);
        std::string err;
        REQUIRE_MESSAGE(server.start(&err), err.c_str());
        updraft::test::TestMachines::of(server);
        const std::string base = "http://127.0.0.1:" + std::to_string(server.port());
        const auto get = [&](const std::string& p, int status = 200)
        {
            const auto a = test::Fetch::run("GET", base + p, "admin");
            REQUIRE_MESSAGE(a.status == status, (p + " " + a.body).c_str());
            return Json::parse(a.body).value_or(Json());
        };

        const std::string m = "?machine=" + Store::kMachine;
        // the sweep at start runs beside the first requests
        UPDRAFT_TRY(base::Text::contains(test::Fetch::run("GET", base + "/admin/audit", "admin").body, "\"sweep\""),
                    10000);

        for (const char* what : { "output", "machines", "script" })
        {
            const Json a = get("/admin/commands/gone/" + std::string(what) + m);
            UPDRAFT_COMPARE(fleet::Removed::fromJson(a["removed"])->text(), std::string("removed after 60 days"));
            REQUIRE(a["final"].asBool());
        }

        const Json text = get("/admin/commands/text-gone/output" + m);
        UPDRAFT_COMPARE(text["removed"]["days"].asInt(), std::int64_t(30));
        REQUIRE(text["final"].asBool());
        UPDRAFT_COMPARE(text["chunks"].size(), std::size_t(0));
        UPDRAFT_COMPARE(get("/admin/commands/text-gone/machines")["machines"][0]["output_removed"]["reason"].asString(),
                        std::string("age"));
        UPDRAFT_COMPARE(get("/admin/commands")["kept_days"].asInt(), std::int64_t(60));
        const Json jobs = get("/admin/jobs");
        UPDRAFT_COMPARE(jobs["kept_days"].asInt(), std::int64_t(60));
        UPDRAFT_COMPARE(jobs["jobs"][0]["command"].asString(), std::string("text-gone"));
        UPDRAFT_COMPARE(jobs["jobs"][0]["output_removed"]["days"].asInt(), std::int64_t(30));
        const std::string installs = "/admin/machines/" + Store::kMachine + "/installs";
        UPDRAFT_COMPARE(get(installs)["installs"][0]["output_removed"]["days"].asInt(), std::int64_t(30));
        UPDRAFT_COMPARE(get(installs)["kept_days"].asInt(), std::int64_t(60));
        UPDRAFT_COMPARE(get(installs + "/log1/output")["removed"]["days"].asInt(), std::int64_t(30));
        UPDRAFT_COMPARE(get(installs + "/log-gone/output")["removed"]["days"].asInt(), std::int64_t(60));
        UPDRAFT_COMPARE(get("/admin/fleet")["reports_kept_days"].asInt(), std::int64_t(60));
        get("/admin/commands/never-was/output" + m, 404); // unknown stays unknown
        get(installs + "/never-was/output", 404);
        REQUIRE(get("/admin/commands/newest/output" + m)["removed"].isNull());
    }

    void optionsAreCheckedAndTheDefaultIsNoted()
    {
        const auto read = [](std::vector<std::string> args, FleetServer::Options* o)
        {
            base::CommandLine c("server", "test");
            HousekeepingOptions::add(c);
            std::string err;
            REQUIRE_MESSAGE(c.parse(args, &err), err.c_str());
            HousekeepingOptions::read(c, o, &err);
            return err;
        };

        FleetServer::Options none;
        UPDRAFT_COMPARE(read({}, &none), std::string());
        UPDRAFT_COMPARE(none.retention.changesDays, 400); // these two have a limit of their own
        UPDRAFT_COMPARE(none.retention.helpDays, 90);
        none.retention.changesDays = none.retention.helpDays = 0;
        REQUIRE(!none.retention.removesAnything());

        const std::string note = HousekeepingOptions::note(none.retention);
        for (const char* name :
             {
                 "--keep-output-days", "--keep-reports-days", "--keep-commands-days", "--keep-audit-days",
                 "--max-output-mib", "also those no machine answered, count towards the 500"
             })
        {
            REQUIRE_MESSAGE(base::Text::contains(note, name), note.c_str());
        }

        FleetServer::Options forever;
        UPDRAFT_COMPARE(
            read(
            {
                "--keep-output-days", "0", "--keep-reports-days=0", "--keep-commands-days", "0", "--keep-audit-days",
                "0", "--max-output-mib", "0", "--keep-changes-days", "0", "--keep-help-days", "0"
            },
                 &forever),
            std::string());
        REQUIRE(!forever.retention.removesAnything());
        UPDRAFT_COMPARE(HousekeepingOptions::note(forever.retention), std::string()); // the owner has said so

        FleetServer::Options some;
        UPDRAFT_COMPARE(read({ "--keep-output-days", "30", "--max-output-mib", "4096" }, &some), std::string());
        UPDRAFT_COMPARE(*some.retention.outputDays, 30);
        UPDRAFT_COMPARE(*some.retention.outputCapBytes, std::int64_t(4096) * 1024 * 1024);
        REQUIRE(!some.retention.reportsDays);
        REQUIRE(!base::Text::contains(HousekeepingOptions::note(some.retention), "keep-output-days"));

        for (const char* bad : { "-1", "x", "", "1.5", " 3", "36501", "99999999999999999999" })
        {
            FleetServer::Options o;
            std::string err;
            REQUIRE_MESSAGE(!HousekeepingOptions::set("keep-output-days", bad, &o, &err), bad);
            REQUIRE(base::Text::contains(err, "--keep-output-days"));
            REQUIRE(!o.retention.outputDays);
        }

        // rollouts are judged from reports, commands and results: those ages have a floor, and the refusal says why
        for (const char* name : { "keep-reports-days", "keep-commands-days" })
        {
            FleetServer::Options o;
            std::string why;

            for (const char* low : { "1", "29" })
            {
                REQUIRE_MESSAGE(!HousekeepingOptions::set(name, low, &o, &why), name);
                REQUIRE_MESSAGE(base::Text::contains(why, "rollout"), why.c_str());
            }

            REQUIRE((!o.retention.reportsDays && !o.retention.commandsDays));

            for (const char* fine : { "0", "30", "365" })
            {
                REQUIRE_MESSAGE(HousekeepingOptions::set(name, fine, &o, &why), why.c_str());
            }
        }

        for (const char* name : { "keep-output-days", "keep-audit-days" })
        {
            FleetServer::Options o;
            std::string why;
            REQUIRE_MESSAGE(HousekeepingOptions::set(name, "1", &o, &why), why.c_str()); // no rollout reads these
        }

        std::string err;
        REQUIRE(!HousekeepingOptions::set("keep-everything", "1", &none, &err));
    }

private:
    // One old finished script with its output, one old install log with its text, two old reports and a new command.
    static void fill(const Store& s)
    {
        s.script("old", 1, 90);
        s.output("old", 1, "abc", 90);
        s.result("old", "applied", "", true, 90);
        s.install("old-log", "succeeded", 90);
        s.output("old-log", 1, "def", 90);
        s.job(Store::kMachine, "1.0.0", "succeeded", 90);
        s.job(Store::kMachine, "1.1.0", "succeeded", 89);
        s.script("newest", 2, 1);
    }

    // Logs nothing was heard of for `days`: three whose work never ended, a finished one and one nobody claims.
    static void unfinished(const Store& s, int days)
    {
        s.script("running", 1, days);
        s.result("running", "applied", "started", false, days);
        s.output("running", 1, "still going", days);
        s.script("no-result-yet", 2, days);
        s.output("no-result-yet", 1, "early", days);
        s.install("log-running", "running", days);
        s.output("log-running", 1, "unpacking", days);
        s.script("done", 3, days);
        s.result("done", "applied", "", true, days);
        s.output("done", 1, "bye", days);
        s.output("nobodys", 1, "stray", days);
    }

    static std::vector<std::int64_t> everything(const Store& s)
    {
        std::vector<std::int64_t> n;

        for (const char* t :
        {
            "commands", "command_results", "command_output", "install_logs", "reports", "server_audit", "removed_data"
        })
        {
            n.push_back(s.rows(t));
        }

        return n;
    }
};

UPDRAFT_CASE(TstRetention, nothingIsRemovedByDefault)
UPDRAFT_CASE(TstRetention, everyKindAgesOutByItsOwnLimit)
UPDRAFT_CASE(TstRetention, agesCountFromTheLastChange)
UPDRAFT_CASE(TstRetention, aScheduledScriptStaysWhileItsRunsAge)
UPDRAFT_CASE(TstRetention, commandsStillNeededStay)
UPDRAFT_CASE(TstRetention, silentCommandsAgeOutUnfinished)
UPDRAFT_CASE(TstRetention, theCapLeavesUnfinishedOutput)
UPDRAFT_CASE(TstRetention, abandonedOutputAgesOutOnceItsCommandExpired)
UPDRAFT_CASE(TstRetention, aPausedJobIsNeverTakenForAbandoned)
UPDRAFT_CASE(TstRetention, aCommandOutlivesItsOutput)
UPDRAFT_CASE(TstRetention, theLatestStateOfEachMachineStays)
UPDRAFT_CASE(TstRetention, theCapRemovesTheOldestFirst)
UPDRAFT_CASE(TstRetention, theCapNeverTakesCommandsResultsOrReports)
UPDRAFT_CASE(TstRetention, aRemovedCommandLeavesATombstone)
UPDRAFT_CASE(TstRetention, batchesAreSmall)
UPDRAFT_CASE(TstRetention, strayRowsDoNotStayForever)
UPDRAFT_CASE(TstRetention, lateReportsForARemovedCommandAreTakenAndNotKept)
UPDRAFT_CASE(TstRetention, aBatchIsShortOnABigDatabase)
UPDRAFT_CASE(TstRetention, aDatabaseErrorEndsTheSweepAndIsNamed)
UPDRAFT_CASE(TstRetention, aNewSqliteFileShrinksAndAnOldOneIsLeftAlone)
UPDRAFT_CASE(TstRetention, theAdminApiSaysWhatWasRemoved)
UPDRAFT_CASE(TstRetention, optionsAreCheckedAndTheDefaultIsNoted)
