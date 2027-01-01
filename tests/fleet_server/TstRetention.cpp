// Ageing data out of the fleet server: what goes, what never does, in which batches, and what the admin API says about
// it afterwards. Each case runs on SQLite, and on PostgreSQL when UPDRAFT_TEST_PG_URL is set.
#include "../../libs/fleet_server/src/FleetServer.h"
#include "../../libs/fleet_server/src/HousekeepingOptions.h"
#include "Store.h"
#include "StoreFixture.h"
#include "support/Fetch.h"
#include "support/TempDir.h"
#include "support/TestAdmin.h"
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

                Store store(url, p);

                fill(store);
                store.script("unanswered", 3, 90);
                store.script("unfinished", 4, 90);
                store.result("unfinished", "applied", "started", false, 90);
                store.output("unfinished", 1, "x", 90);

                const auto before = everything(store);

                UPDRAFT_COMPARE(store.sweep(), 1);
                REQUIRE(everything(store) == before);
                REQUIRE(!store.retention->counts().any());
            }
        }
    }

    void everyKindAgesOutByItsOwnLimit()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url, limits(30, 60, 40, 50));

            fill(store);
            store.audit->read("script-read", "old", {}, store.daysAgo(51));
            store.audit->read("script-read", "young", {}, store.daysAgo(49));
            store.sweep();
            REQUIRE(!store.has("old"));
            REQUIRE(!store.hasOutput("old"));
            UPDRAFT_COMPARE(store.count("SELECT COUNT(*) FROM command_results WHERE command = 'old'"), std::int64_t(0));
            UPDRAFT_COMPARE(store.rows("install_logs"), std::int64_t(0));
            UPDRAFT_COMPARE(store.rows("server_audit"), std::int64_t(1));
            UPDRAFT_COMPARE(store.rows("reports"), std::int64_t(1)); // the newest one of its machine

            const Retention::Counts& counts = store.retention->counts();

            UPDRAFT_COMPARE(counts.outputs, std::int64_t(2));
            UPDRAFT_COMPARE(counts.outputBytes, std::int64_t(6));
            UPDRAFT_COMPARE(counts.commands, std::int64_t(1));
            UPDRAFT_COMPARE(counts.results, std::int64_t(1));
            UPDRAFT_COMPARE(counts.installs, std::int64_t(1));
            UPDRAFT_COMPARE(counts.reports, std::int64_t(1));
            UPDRAFT_COMPARE(counts.audit, std::int64_t(1));
            REQUIRE(store.has("newest"));
        }
    }

    // A script with times of its own stays while it still runs somewhere; each run ages by itself, output and result.
    void aScheduledScriptStaysWhileItsRunsAge()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url, limits(30, {}, 30));
            fleet::Command command = Store::command("task", 1, CommandAction::RunScript, store.daysAgo(90));

            command.schedule.emplace();
            command.schedule->name = "Clean up";
            command.schedule->kind = fleet::TaskSchedule::Kind::Every;
            command.schedule->until = store.daysAgo(-5);
            store.push(command, store.daysAgo(90));
            store.result("task", "applied", "scheduled", true, 90);

            const std::string old = fleet::TaskRun::id("task", store.daysAgo(60));
            const std::string young = fleet::TaskRun::id("task", store.daysAgo(2));

            for (const auto& [id, days] : { std::pair{ old, 60 }, std::pair{ young, 2 } })
            {
                store.output(id, 1, "x", days);
                store.result(id, "applied", "", true, days);
            }

            store.script("newest", 2, 1);
            store.sweep();
            REQUIRE(store.has("task"));
            REQUIRE(!store.hasOutput(old));
            REQUIRE(store.hasOutput(young));
            UPDRAFT_COMPARE(store.count("SELECT COUNT(*) FROM command_results WHERE command = ?", { old }),
                            std::int64_t(0));
            UPDRAFT_COMPARE((*store.queue->results().runs("task", {}))["runs"].size(), std::size_t(1));
            UPDRAFT_COMPARE(store.queue->jobs({ Store::kMachine })["jobs"][0]["task"].asString(), std::string("task"));
            store.now += std::chrono::days(40);
            store.sweep();
            REQUIRE(!store.has("task"));
            UPDRAFT_COMPARE(store.count("SELECT COUNT(*) FROM command_results WHERE command = ?", { young }),
                            std::int64_t(0));
        }
    }

    // One day under the limit stays; the limit counts from the last thing that happened, not the first.
    void agesCountFromTheLastChange()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url, limits(30, {}, 30));

            store.script("late", 1, 90);
            store.output("late", 1, "one", 80);
            store.output("late", 2, "two", 29);
            store.result("late", "applied", "", true, 29);
            store.script("newest", 2, 1);
            store.sweep();
            REQUIRE(store.has("late"));
            UPDRAFT_COMPARE(store.count("SELECT COUNT(*) FROM command_output"),
                            std::int64_t(2)); // a log goes whole or not at all
        }
    }

    void commandsStillNeededStay()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url, limits(30, 30, 30));
            const auto month = std::chrono::hours(24 * 30);

            store.push(Store::command("not-expired", 1, CommandAction::CheckNow, store.daysAgo(29), month),
                       store.daysAgo(29));
            store.push(Store::command("expired-lately", 2, CommandAction::CheckNow, store.daysAgo(45), month),
                       store.daysAgo(45)); // 15 days ago
            store.script("result-lately", 3, 90);
            store.result("result-lately", "applied", "started", false, 29);
            store.script("output-lately", 4, 90);
            store.result("output-lately", "applied", "started", false, 90);
            store.output("output-lately", 1, "x", 29);
            store.push(Store::command("install-lately", 5, CommandAction::Install, store.daysAgo(90)),
                       store.daysAgo(90));
            store.install("install-lately", "running", 29);
            store.script("highest-serial", 6, 90);
            store.sweep();

            for (const char* id :
            {
                "not-expired", "expired-lately", "result-lately", "output-lately", "install-lately", "highest-serial"
            })
            {
                REQUIRE_MESSAGE(store.has(id), id);
            }

            REQUIRE(store.hasOutput("output-lately"));
        }
    }

    // Expired and silent for the whole age: gone, however it ended or did not, and the tombstone says how many never
    // finished.
    void silentCommandsAgeOutUnfinished()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url, limits({}, {}, 30));

            store.script("never-answered", 1, 90); // names one machine

            fleet::Command everyone = Store::command("everyone-silent", 2, CommandAction::CheckNow, store.daysAgo(90));

            everyone.machines.clear();
            everyone.allMachines = true;
            store.push(everyone, store.daysAgo(90));
            store.script("one-of-two", 3, 90);
            store.result("one-of-two", "applied", "", true, 90);
            store.result("one-of-two", "applied", "queued", false, 90, Store::kOther);
            store.push(Store::command("installing", 4, CommandAction::Install, store.daysAgo(90)), store.daysAgo(90));
            store.result("installing", "applied", "", false, 90);
            store.install("installing", "running", 90);
            store.push(Store::command("installed", 5, CommandAction::Install, store.daysAgo(90)), store.daysAgo(90));
            store.result("installed", "applied", "", false, 90);
            store.install("installed", "succeeded", 90);
            store.push(Store::command("old-agent", 6, CommandAction::Pause, store.daysAgo(90)), store.daysAgo(90));
            store.result("old-agent", "applied", "", false, 90);
            store.script("refused", 7, 90);
            store.result("refused", "refused", "scripts-off", false, 90);
            store.script("newest", 8, 1);
            store.sweep();
            UPDRAFT_COMPARE(store.rows("commands"), std::int64_t(1)); // so they no longer count towards the 500

            const auto text = [&](const char* id)
            {
                return store.removed->find(RemovedData::Kind::Command, id, {})->text();
            };

            UPDRAFT_COMPARE(text("never-answered"), std::string("removed after 30 days; no machine ever answered"));
            UPDRAFT_COMPARE((*store.removed->commandAnswer("never-answered"))["removed"]["unfinished"].asInt(),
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
            Store store(url, limits({}, {}, {}, {}, 1));

            unfinished(store, 90);
            store.output("nobodys-yet", 1, "new", 0);
            store.sweep();

            for (const char* id : { "running", "no-result-yet", "log-running", "nobodys-yet" })
            {
                REQUIRE_MESSAGE(store.hasOutput(id), id);
            }

            REQUIRE(!store.hasOutput("done"));
            REQUIRE(!store.hasOutput("nobodys"));
            UPDRAFT_COMPARE(store.retention->counts().overCapBytes,
                            std::int64_t(11 + 5 + 9 + 3 - 1)); // said, not hidden
        }
    }

    void abandonedOutputAgesOutOnceItsCommandExpired()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url, limits(10));

            unfinished(store, 90);

            const auto month = std::chrono::hours(24 * 30);

            store.push(Store::command("valid", 10, CommandAction::RunScript, store.daysAgo(20), month),
                       store.daysAgo(20)); // silent, but not expired
            store.result("valid", "applied", "started", false, 20);
            store.output("valid", 1, "x", 20);
            store.script("spoke-lately", 11, 90);
            store.result("spoke-lately", "applied", "started", false, 9);
            store.output("spoke-lately", 1, "x", 90);
            store.sweep();

            for (const char* id : { "running", "no-result-yet", "log-running", "done", "nobodys" })
            {
                REQUIRE_MESSAGE(!store.hasOutput(id), id);
            }

            for (const char* id : { "valid", "spoke-lately" })
            {
                REQUIRE_MESSAGE(store.hasOutput(id), id);
            }

            REQUIRE(store.has("running")); // only the text: commands have their own limit

            Json page = *store.queue->results().output("running", Store::kMachine, 0);

            REQUIRE(!page["final"].asBool());
            store.removed->annotateOutput("running", Store::kMachine, &page);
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
            Store store(url, limits(1, 30, 30));

            store.script("paused", 1, 3);
            store.output("paused", 1, "before the pause", 3);
            store.result("paused", "applied", "paused", false, 2);
            store.script("newest", 2, 1);

            const auto at = [&](std::chrono::hours after)
            {
                const auto t = store.daysAgo(2) + after;
                while (store.retention->step(t))
                {
                }
            };

            for (int h : { 1, 23, 24, 25, 36, 47 })
            {
                at(std::chrono::hours(h));
                REQUIRE_MESSAGE(store.hasOutput("paused"), std::to_string(h).c_str());
            }

            REQUIRE(store.has("paused"));
            at(std::chrono::hours(49)); // no pause lasts this long
            REQUIRE(!store.hasOutput("paused"));
        }
    }

    // Keeping output forever means the command it belongs to stays too.
    void aCommandOutlivesItsOutput()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url, limits(0, 10, 10));

            fill(store);
            store.sweep();
            REQUIRE(store.has("old"));
            REQUIRE(store.hasOutput("old"));
            UPDRAFT_COMPARE(store.rows("install_logs"), std::int64_t(1)); // likewise the install log's entry
        }
    }

    void theLatestStateOfEachMachineStays()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url, limits(1, 1, 1, 1, 1));

            for (int i = 0; i < 5; ++i)
            {
                store.job(Store::kMachine, "1.0." + std::to_string(i), "succeeded", 100 - i);
            }

            store.job(Store::kMachine, "2.0.0", "failed", 80);
            store.job(Store::kMachine, "2.0.1", "failed", 79);
            store.job(Store::kOther, "1.0.0", "failed", 100);

            Json state;

            state.set("type", "state")
                .set("machine", Store::kMachine)
                .set("products", Json::Array{ Json().set("product", "acme").set("installed", "1.0.4") });
            store.report(state, 100);

            Json telemetry;

            telemetry.set("type", "telemetry")
                .set("machine", Store::kMachine)
                .set("facts", Json().set("disk.free_gb", 5));
            store.report(telemetry, 100);

            std::string why;

            REQUIRE(store.machines->rules().set(Json(Json::Array
            {
                Json()
                    .set("id", "r")
                    .set("title", "t")
                    .set("fact", "disk.free_gb")
                    .set("op", "gt")
                    .set("value", 1)
            }),
                                                &why));
            store.sweep();
            UPDRAFT_COMPARE(store.count("SELECT COUNT(*) FROM reports WHERE machine = ?", { Store::kMachine }),
                            std::int64_t(2));
            UPDRAFT_COMPARE(store.count("SELECT COUNT(*) FROM reports WHERE version IN ('1.0.4', '2.0.1')"),
                            std::int64_t(2)); // its last success and its last report
            UPDRAFT_COMPARE(store.count("SELECT COUNT(*) FROM reports WHERE machine = ?", { Store::kOther }),
                            std::int64_t(1));

            for (const char* t : { "machine_state", "machine_telemetry", "telemetry_history", "rules" })
            {
                UPDRAFT_COMPARE(store.rows(t), std::int64_t(1));
            }
        }
    }

    void theCapRemovesTheOldestFirst()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url, limits({}, {}, {}, {}, 2500));

            for (int i = 1; i <= 5; ++i)
            {
                const std::string id = "job" + std::to_string(i);

                store.script(id, i, 10 - i);
                store.output(id, 1, std::string(1000, 'x'), 10 - i);
                store.result(id, "applied", "", true, 10 - i);
            }

            store.sweep();

            for (const char* id : { "job1", "job2", "job3" })
            {
                REQUIRE_MESSAGE(!store.hasOutput(id), id);
            }

            for (const char* id : { "job4", "job5" })
            {
                REQUIRE_MESSAGE(store.hasOutput(id), id);
            }

            for (int i = 1; i <= 5; ++i)
            {
                REQUIRE(store.has("job" + std::to_string(i))); // only the text goes
            }

            const auto why = store.removed->find(RemovedData::Kind::Output, "job1", Store::kMachine);

            REQUIRE(why);
            UPDRAFT_COMPARE(why->text(), std::string("removed to keep stored output under 2.44 KiB"));
            store.sweep();
            REQUIRE(!store.retention->counts().any()); // under the cap: nothing more to do
        }
    }

    // The cap takes text only. What a rollout is judged by stays, however old and however far over the cap.
    void theCapNeverTakesCommandsResultsOrReports()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url, limits({}, {}, {}, {}, 1));

            fill(store);

            const auto kept = [&]
            {
                return std::vector
                {
                    store.rows("commands"), store.rows("command_results"), store.rows("install_logs"),
                    store.rows("reports")
                };
            };

            const auto before = kept();

            store.sweep();
            UPDRAFT_COMPARE(store.rows("command_output"), std::int64_t(0));
            REQUIRE(kept() == before);

            const Json machines = *store.queue->results().machines("old");

            UPDRAFT_COMPARE(machines["machines"][0]["outcome"].asString(), std::string("applied"));
            REQUIRE(machines["machines"][0]["final"].asBool());
            REQUIRE(!store.removed->commandAnswer("old")); // the command itself was not removed
        }
    }

    // A removed command is told from one that never was, for a year; then its marker goes too.
    void aRemovedCommandLeavesATombstone()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url, limits(30, {}, 60));

            fill(store);
            store.sweep();
            REQUIRE(!store.has("old"));

            const auto gone = store.removed->commandAnswer("old");

            REQUIRE(gone);
            UPDRAFT_COMPARE((*gone)["removed"]["at"].asString(), base::Time::toIso(store.now));
            UPDRAFT_COMPARE((*gone)["removed"]["days"].asInt(), std::int64_t(60));
            REQUIRE((*gone)["machines"].isArray()); // what an older client reads is there, and empty
            REQUIRE(!store.removed->commandAnswer("never-was"));

            const auto later = [&](int days)
            {
                const auto t = store.now + std::chrono::days(days);
                while (store.retention->step(t))
                {
                }
            };

            later(Retention::kMarkerDays - 1);
            REQUIRE(store.removed->commandAnswer("old"));
            later(Retention::kMarkerDays + 1);
            REQUIRE(!store.removed->commandAnswer("old"));
        }
    }

    void batchesAreSmall()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url, limits(30, 30, 30, 30));

            store.script("big", 1, 90);
            store.result("big", "applied", "", true, 90);
            store.script("newest", 2, 1);

            {
                db::Transaction tx(*store.db); // one commit: the fixture's rows, not the sweep, would take the time

                for (int i = 1; i <= 1050; ++i)
                {
                    REQUIRE(store.db->execute(
                        "INSERT INTO command_output(command, machine, seq, stream, data, size, received) VALUES ('big',?,?,'out','x',1,?)",
                        { Store::kMachine, std::int64_t(i), base::Time::toIso(store.daysAgo(90)) }));
                }

                for (int i = 1; i <= 1200; ++i)
                {
                    REQUIRE(store.db->execute(
                        "INSERT INTO reports(received, machine, product, version, outcome) VALUES (?,?,'acme','1.0.0','succeeded')",
                        { base::Time::toIso(store.daysAgo(90)), Store::kMachine }));
                }

                REQUIRE(tx.commit());
            }

            std::int64_t chunks = store.rows("command_output");
            std::int64_t reports = store.rows("reports");
            int steps = 0;

            for (bool more = true; more;)
            {
                more = store.retention->step(store.now);
                REQUIRE(++steps < 1000);

                const std::int64_t c = store.rows("command_output");
                const std::int64_t rows = store.rows("reports");

                REQUIRE(chunks - c <= Retention::kOutputRows);
                REQUIRE(reports - rows <= Retention::kRows);

                // a log that is half gone already says so
                if (c < 1050 && c > 0)
                {
                    REQUIRE(store.removed->find(RemovedData::Kind::Output, "big", Store::kMachine));
                }

                chunks = c;
                reports = rows;
            }

            REQUIRE(steps >= 9 + 6 + 3);
            UPDRAFT_COMPARE(chunks, std::int64_t(0));
            UPDRAFT_COMPARE(reports, std::int64_t(1));
            UPDRAFT_COMPARE(store.retention->counts().outputs, std::int64_t(1));
        }
    }

    // What no command here ever claimed ages out like the rest.
    void strayRowsDoNotStayForever()
    {
        for (const std::string& url : Store::urls())
        {
            Store store(url, limits(30, {}, 30));

            store.output("stray", 1, "x", 20);
            store.result("stray", "applied", "", true, 20);
            store.sweep();
            REQUIRE(store.hasOutput("stray"));

            const auto later = store.now + std::chrono::days(11);
            while (store.retention->step(later))
            {
            }

            REQUIRE(!store.hasOutput("stray"));
            UPDRAFT_COMPARE(store.rows("command_results"), std::int64_t(0));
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
            Store store("sqlite://" + path);
            store.now = base::Time::now();
            const auto command = Store::command("gone", 1, CommandAction::RunScript, store.daysAgo(90));

            envelope = test::Operators::sign(command, test::Operator("", {}));
            store.push(command, store.daysAgo(90));
            store.result("gone", "applied", "started", false, 90);
            store.push(Store::command("gone-install", 2, CommandAction::Install, store.daysAgo(90)), store.daysAgo(90));
            store.install("gone-install", "running",
                          31); // its entry outlives the command (60 days): the end still belongs to it
            store.script("newest", 3, 1);
        }

        FleetServer::Options options;
        options.dataFile = path;
        options.retention = limits(30, 60, 30);
        std::string err;

        {
            FleetServer server(options);

            REQUIRE_MESSAGE(server.start(&err), err.c_str());
            updraft::test::TestMachines::of(server);
            updraft::test::TestAdmin::of(server);

            const std::string base = "http://127.0.0.1:" + std::to_string(server.port());
            const std::string text = "\"machine\":\"" + Store::kMachine + "\"";

            const auto get = [&](const std::string& p)
            {
                return Json::parse(test::Fetch::run("GET", base + p, ::updraft::test::TestAdmin::kToken).body)
                    .value_or(Json());
            };

            UPDRAFT_TRY(base::Text::contains(
                            test::Fetch::run("GET", base + "/admin/audit", ::updraft::test::TestAdmin::kToken).body,
                            "\"sweep\""),
                        10000);

            const std::string body =
                "{" + text + ",\"reports\":[{\"type\":\"command_result\"," + text +
                R"(,"command":"gone","outcome":"applied","code":"","final":true},)" + "{\"type\":\"command_output\"," +
                text + R"(,"command":"gone","seq":7,"stream":"out","data":"late"},)" + "{\"type\":\"install_log\"," +
                text + R"(,"log":"gone","product":"acme","version":"1.2.3","kind":"install","state":"succeeded"},)" +
                "{\"type\":\"install_log\"," + text +
                R"(,"log":"gone-install","product":"acme","version":"1.2.3","kind":"install","state":"succeeded"}]})";
            const auto result = test::Fetch::run("POST", base + "/v1/report", {}, body);

            UPDRAFT_COMPARE(result.status, 200); // any 2xx empties the agent's outbox of these

            const Json answer = Json::parse(result.body).value_or(Json());

            UPDRAFT_COMPARE(answer["accepted"].asInt(), std::int64_t(4));
            UPDRAFT_COMPARE(answer["commands"].size(), std::size_t(0));
            UPDRAFT_COMPARE(get("/admin/commands/gone/machines")["removed"]["unfinished"].asInt(), std::int64_t(1));
            UPDRAFT_COMPARE(get("/admin/machines/" + Store::kMachine + "/installs")["installs"][0]["state"].asString(),
                            std::string("succeeded"));
            UPDRAFT_COMPARE(
                test::Fetch::run("POST", base + "/admin/commands", ::updraft::test::TestAdmin::kToken, envelope).status,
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
        Store store("sqlite://" + dir.filePath("big.sqlite"));
        const std::string old = base::Time::toIso(store.daysAgo(90));
        const std::string chunk(2000, 'x');

        for (int i = 1; i <= 499; ++i)
        {
            store.push(Store::command("cmd-" + std::to_string(i), i, CommandAction::Install, store.daysAgo(90)),
                       store.daysAgo(90));
        }

        db::Transaction tx(*store.db);

        for (int i = 0; i < 100000; ++i)
        {
            const std::string machine = Store::kMachine + std::to_string(i % 1000),
                              log = i < 49900 ? "cmd-" + std::to_string(1 + i / 100) : "log-" + std::to_string(i);

            REQUIRE(store.db->execute(
                "INSERT INTO install_logs(machine, log, product, version, kind, state, started, updated) VALUES (?,?,'acme','1.0.0','install','succeeded',?,?)",
                { machine, log, old, old }));
            REQUIRE(store.db->execute(
                "INSERT INTO command_results(command, machine, received, outcome, code) VALUES (?,?,?,'applied','')",
                { log, machine, old }));

            for (int seq = 1; seq <= 2; ++seq)
            {
                REQUIRE(store.db->execute(
                    "INSERT INTO command_output(command, machine, seq, stream, data, size, received) VALUES (?,?,?,'out',?,2000,?)",
                    { log, machine, std::int64_t(seq), chunk, old }));
            }

            REQUIRE(store.db->execute(
                "INSERT INTO reports(received, machine, product, version, outcome) VALUES (?,?,'acme','1.0.0','succeeded')",
                { old, machine }));
        }

        REQUIRE(tx.commit());

        const auto start = std::chrono::steady_clock::now();

        store.limit(limits(30, 30, 30, 30, 1024 * 1024));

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
            const auto plan = store.db->queryRow(std::string("EXPLAIN QUERY PLAN ") + sql);

            REQUIRE(plan);
            REQUIRE_MESSAGE(base::Text::contains(plan->text(3), "COVERING INDEX idx_output_size"),
                            plan->text(3).c_str());
        }

        std::vector<double> steps;

        for (bool more = true; more;)
        {
            const auto from = std::chrono::steady_clock::now();

            more = store.retention->step(store.now);
            steps.push_back(ms(from));
        }

        REQUIRE_MESSAGE(store.retention->error().empty(), store.retention->error().c_str());
        std::ranges::sort(steps);
        std::printf("%zu steps: median %.1f ms, longest %.1f ms; %s\n", steps.size(), steps[steps.size() / 2],
                    steps.back(), store.retention->counts().toJson().dump().c_str());
        REQUIRE(steps.back() < 2000);
    }

    void aDatabaseErrorEndsTheSweepAndIsNamed()
    {
        Store store("sqlite::memory:", limits({}, 30));

        REQUIRE(store.db->execute("DROP TABLE reports"));

        int steps = 0;
        while (store.retention->step(store.now))
        {
            REQUIRE(++steps < 100);
        }

        REQUIRE(base::Text::contains(store.retention->error(), "reports"));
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

        Store store("sqlite://" + path, limits(30));

        UPDRAFT_COMPARE(store.count("PRAGMA auto_vacuum"), std::int64_t(2));
        store.script("big", 1, 90);
        store.result("big", "applied", "", true, 90);

        for (int i = 1; i <= 200; ++i)
        {
            store.output("big", i, std::string(16 * 1024, 'S'), 90);
        }

        REQUIRE(store.db->query("PRAGMA wal_checkpoint(TRUNCATE)"));

        const auto full = std::filesystem::file_size(path);

        REQUIRE(full > 3 * 1024 * 1024);

        const int steps = store.sweep();

        REQUIRE(steps >= 9 + 3); // nine kinds of work, and the pages go back in batches too
        REQUIRE(store.db->query("PRAGMA wal_checkpoint(TRUNCATE)"));
        REQUIRE(std::filesystem::file_size(path) < full / 2);
        REQUIRE(!base::Text::contains(base::Fs::readFile(path, 64 << 20).value_or(std::string(64, 'S')),
                                      std::string(64, 'S'))); // and the text is gone from what is left
        UPDRAFT_COMPARE(store.db->queryRow("PRAGMA integrity_check")->text(0), std::string("ok"));
    }

    void theAdminApiSaysWhatWasRemoved()
    {
        test::TempDir dir;
        const std::string path = dir.filePath("fleet.sqlite");

        {
            Store store("sqlite://" + path);
            store.now = base::Time::now(); // the server sweeps by the real clock

            store.script("gone", 1, 90);
            store.result("gone", "applied", "", true, 90);
            store.script("text-gone", 2, 35);
            store.output("text-gone", 1, "hello", 35);
            store.result("text-gone", "applied", "", true, 35);
            store.install("log1", "succeeded", 35);
            store.output("log1", 1, "unpacking", 35);
            store.install("log-gone", "succeeded", 90);
            store.script("newest", 3, 1);
        }

        FleetServer::Options options;
        options.dataFile = path;
        options.retention = limits(30, 60, 60);
        FleetServer server(options);
        std::string err;

        REQUIRE_MESSAGE(server.start(&err), err.c_str());
        updraft::test::TestMachines::of(server);
        updraft::test::TestAdmin::of(server);

        const std::string base = "http://127.0.0.1:" + std::to_string(server.port());

        const auto get = [&](const std::string& p, int status = 200)
        {
            const auto result = test::Fetch::run("GET", base + p, ::updraft::test::TestAdmin::kToken);

            REQUIRE_MESSAGE(result.status == status, (p + " " + result.body).c_str());
            return Json::parse(result.body).value_or(Json());
        };

        const std::string otherText = "?machine=" + Store::kMachine;

        // the sweep at start runs beside the first requests
        UPDRAFT_TRY(
            base::Text::contains(
                test::Fetch::run("GET", base + "/admin/audit", ::updraft::test::TestAdmin::kToken).body, "\"sweep\""),
            10000);

        for (const char* what : { "output", "machines", "script" })
        {
            const Json answer = get("/admin/commands/gone/" + std::string(what) + otherText);

            UPDRAFT_COMPARE(fleet::Removed::fromJson(answer["removed"])->text(), std::string("removed after 60 days"));
            REQUIRE(answer["final"].asBool());
        }

        const Json text = get("/admin/commands/text-gone/output" + otherText);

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
        get("/admin/commands/never-was/output" + otherText, 404); // unknown stays unknown
        get(installs + "/never-was/output", 404);
        REQUIRE(get("/admin/commands/newest/output" + otherText)["removed"].isNull());
    }

    void optionsAreCheckedAndTheDefaultIsNoted()
    {
        const auto read = [](std::vector<std::string> args, FleetServer::Options* o)
        {
            base::CommandLine line("server", "test");

            HousekeepingOptions::add(line);

            std::string err;

            REQUIRE_MESSAGE(line.parse(args, &err), err.c_str());
            HousekeepingOptions::read(line, o, &err);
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
            FleetServer::Options options;
            std::string err;

            REQUIRE_MESSAGE(!HousekeepingOptions::set("keep-output-days", bad, &options, &err), bad);
            REQUIRE(base::Text::contains(err, "--keep-output-days"));
            REQUIRE(!options.retention.outputDays);
        }

        // rollouts are judged from reports, commands and results: those ages have a floor, and the refusal says why
        for (const char* name : { "keep-reports-days", "keep-commands-days" })
        {
            FleetServer::Options options;
            std::string why;

            for (const char* low : { "1", "29" })
            {
                REQUIRE_MESSAGE(!HousekeepingOptions::set(name, low, &options, &why), name);
                REQUIRE_MESSAGE(base::Text::contains(why, "rollout"), why.c_str());
            }

            REQUIRE((!options.retention.reportsDays && !options.retention.commandsDays));

            for (const char* fine : { "0", "30", "365" })
            {
                REQUIRE_MESSAGE(HousekeepingOptions::set(name, fine, &options, &why), why.c_str());
            }
        }

        for (const char* name : { "keep-output-days", "keep-audit-days" })
        {
            FleetServer::Options options;
            std::string why;

            REQUIRE_MESSAGE(HousekeepingOptions::set(name, "1", &options, &why), why.c_str()); // no rollout reads these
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
        std::vector<std::int64_t> list;

        for (const char* t :
        {
            "commands", "command_results", "command_output", "install_logs", "reports", "server_audit", "removed_data"
        })
        {
            list.push_back(s.rows(t));
        }

        return list;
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
