// Fleet reports: agents report each job to updraftfleetd (queued while it is unreachable), admins read the
// summary with updraftctl fleet status, and policy promote/rollout warn when the newest version fails too often.
#include "../../libs/fleet_server/src/FleetServer.h"
#include "../../libs/server_stores/src/CommandQueue.h"
#include "../../libs/server_stores/src/FleetSummary.h"
#include "../../libs/server_stores/src/MachineStore.h"
#include "../../libs/server_stores/src/ReportStore.h"
#include "AgentFixture.h"
#include "CommandRig.h"
#include "Fixture.h"
#include "Http.h"
#include "support/Date.h"
#include "support/DateTime.h"
#include "support/DeadlineTimer.h"
#include "support/Dir.h"
#include "support/Env.h"
#include "support/Fetch.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/FleetServerTest.h"
#include "support/JsonOps.h"
#include "support/Process.h"
#include "support/TempDir.h"
#include "support/TestAdmin.h"
#include "support/TestUtil.h"
#include "support/TextOps.h"
#include "support/Time.h"
#include "support/Url.h"
#include "TestEngine.h"
#include "updraft/agent/ReportFacts.h"
#include "updraft/agent/WorkControl.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/HoldRule.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"
#include "updraft/model/InstallGate.h"
#include "updraft/model/PolicyTarget.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using namespace agenttest;
static std::string engineErr; // what the engine said last (its calls take std strings)

namespace
{

const std::string kGoodReport =
    R"({"machine":"0123456789abcdef0123456789abcdef","platform":"macos-arm64","agent":"0.1.0","product":"acme-app","from":"","version":"1.0.0","channel":"stable","kind":"install","automatic":true,"outcome":"succeeded","rollback":false,"ts":"2026-12-17T10:00:00Z"})";

const std::string kBadMachine =
    R"({"machine":"/Users/someone","product":"acme-app","version":"1.0.0","outcome":"succeeded"})";

const std::string kBadOutcome =
    R"({"machine":"0123456789abcdef","product":"acme-app","version":"1.0.0","outcome":"exploded"})";

// Whether `body` names `path` in any spelling: as given, with forward or back slashes, or JSON-escaped. An empty
// path names nothing.
bool mentions(const std::string& body, std::string path)
{
    if (path.empty())
    {
        return false;
    }

    std::string fwd = path;
    std::string back = path;

    std::ranges::replace(fwd, '\\', '/');
    std::ranges::replace(back, '/', '\\');

    const std::string escaped = ::updraft::base::Text::replaceAll(back, "\\", "\\\\");
    for (const std::string& f : { path, fwd, back, escaped })
    {
        if (::updraft::base::Text::contains(body, f))
        {
            return true;
        }
    }

    return false;
}

::updraft::base::Json productSummary(const ::updraft::base::Json& s, const std::string& name = "acme-app")
{
    for (const ::updraft::base::Json& v : s["products"])
    {
        if (v["product"].asString() == name)
        {
            return v;
        }
    }

    return ::updraft::test::JsonOps::object();
}

// updraftctl knows the root and the accounts of this fixture's fleet
void knows(::updraft::test::Process& p, const Fixture* of)
{
    if (!of)
    {
        return;
    }

    ::updraft::base::Environment env = ::updraft::base::Environment::system();

    of->fleet.tell(of->root, &env);
    p.setProcessEnvironment(env);
}

// runs updraftctl while this process keeps serving (the server lives in-process)
std::pair<int, std::string> ctl(const std::vector<std::string>& args, const Fixture* of = nullptr)
{
    ::updraft::test::Process p;

    knows(p, of);
    p.start(UPDRAFTCTL_EXE, args);

    if (!p.waitForStarted(5000))
    {
        return { -1, {} };
    }

    ::updraft::test::DeadlineTimer limit(60000);
    while (p.state() != ::updraft::test::Process::NotRunning && !limit.hasExpired())
    {
        ::updraft::test::Wait::wait(20);
    }

    return { p.exitCode(), std::string(p.readAllStandardOutput() + p.readAllStandardError()) };
}

// The same, with `tick` called while it runs (a stand-in for the agent that answers).
std::pair<int, std::string> ctlWith(const std::vector<std::string>& args, const Fixture& of,
                                    const std::function<void()>& tick)
{
    ::updraft::test::Process p;

    knows(p, &of);
    p.start(UPDRAFTCTL_EXE, args);

    if (!p.waitForStarted(5000))
    {
        return { -1, {} };
    }

    ::updraft::test::DeadlineTimer limit(60000);
    while (p.state() != ::updraft::test::Process::NotRunning && !limit.hasExpired())
    {
        tick();
        ::updraft::test::Wait::wait(50);
    }

    return { p.exitCode(), std::string(p.readAllStandardOutput() + p.readAllStandardError()) };
}

updraft::fleet::Command installCommand(std::int64_t serial, const std::string& version, const std::string& machine,
                                       const std::string& id = {})
{
    updraft::fleet::Command command;
    command.id = (id.empty() ? ::updraft::base::Text::qtArg(std::string("cmd-%1"), std::to_string(serial)) : id);
    command.serial = serial;
    command.issued = updraft::base::Time::now() - std::chrono::seconds(30);
    command.expires = command.issued + std::chrono::hours(1);
    command.action = updraft::fleet::CommandAction::Install;
    command.product = "acme-app";
    command.version = version;
    command.overrideWindow = true;
    command.machines = { machine };

    return command;
}

// The engine's entry for a command's work ({} when it has none): kind and state.
::updraft::base::Json workFor(const AgentEngine& e, const std::string& id)
{
    const ::updraft::base::Json all = e.work().list();
    for (const ::updraft::base::Json& w : all.array())
    {
        if (w["command"].asString() == id)
        {
            return w;
        }
    }

    return {};
}

}

class TstFleet
{
public:
    // The std helpers give what the Qt code they replaced gave.
    void installGateOrder()
    {
        using updraft::InstallGate;
        using namespace std::chrono;
        const updraft::base::TimePoint now = updraft::base::TimePoint(hours(500000));
        updraft::MaintenanceWindow closed;
        closed.enabled = true;
        closed.startMinute = 120;
        closed.endMinute = 180;
        InstallGate::Inputs in;
        in.now = now;

        UPDRAFT_COMPARE(InstallGate::decide(in).reason, std::string("approval")); // ask mode, not approved
        in.automatic = true;
        UPDRAFT_COMPARE(InstallGate::decide(in).reason, std::string()); // auto, no window
        in.publisherNext = now + hours(5);
        UPDRAFT_COMPARE(InstallGate::decide(in).reason, std::string("scheduled")); // the publisher's date first
        REQUIRE(InstallGate::decide(in).until == now + hours(5));
        in.publisherNext.reset();
        in.automatic = false;
        in.since = now - hours(30);
        in.forceAfterHours = 24;
        UPDRAFT_COMPARE(InstallGate::decide(in).reason, std::string()); // forced: the clock ran out
        in.floor = now - hours(10);
        UPDRAFT_COMPARE(InstallGate::decide(in).reason, std::string("approval")); // ...counted from the floor
        REQUIRE(InstallGate::decide(in).until == now + hours(14));
        in.approved = true;
        in.chosen = now + hours(2);
        UPDRAFT_COMPARE(InstallGate::decide(in).reason, std::string("scheduled")); // the user's time
        in.chosen = now - hours(1);
        UPDRAFT_COMPARE(InstallGate::decide(in).reason, std::string());
        in.chosen.reset();
        in.window = &closed;

        const auto decide = InstallGate::decide(in); // the window is in local time: check against its own answer

        UPDRAFT_COMPARE(decide.reason, closed.contains(now) ? std::string() : std::string("window"));

        if (!decide.reason.empty())
        {
            REQUIRE(decide.until == closed.nextStart(now));
        }
    }

    // No publisher schedule means "now", exactly: a later reading of the clock must not look like a publisher date.
    // Servers in the field hold command rows the Qt relay wrote: the std queue must write the same bytes.
    void commandQueueRowsKeepTheirFormat()
    {
        std::string err;
        const auto db = updraft::db::Database::open("sqlite://:memory:", &err);

        REQUIRE_MESSAGE(db, err.c_str());

        CommandQueue queue(*db);

        REQUIRE(queue.createTables(&err));

        const auto somebody = ::updraft::test::Operator::everything();
        auto result = installCommand(7, "2.0.0", "00112233aabbccdd");
        result.hostGroups = { "lab" };
        const auto now = updraft::base::Time::parseIso("2026-03-29T01:30:00.250Z").value();
        result.issued = now;
        result.expires = now + std::chrono::hours(1);
        std::string id;

        UPDRAFT_COMPARE(queue.enqueue(::updraft::test::Operators::sign(result, somebody), now, &id), std::string());

        const auto row = db->queryRow("SELECT received, expires, targets FROM commands");

        UPDRAFT_COMPARE(row->text(0), std::string("2026-03-29T01:30:00Z"));
        UPDRAFT_COMPARE(row->text(1), std::string("2026-03-29T02:30:00Z"));
        UPDRAFT_COMPARE(row->text(2),
                        std::string(R"({"all":false,"host_groups":["lab"],"machines":["00112233aabbccdd"]})"));
        UPDRAFT_COMPARE(queue.deliverable("00112233aabbccdd", {}, {}, now).size(), std::size_t(1));
        UPDRAFT_COMPARE(queue.deliverable("00112233aabbccdd", {}, {}, result.expires).size(), std::size_t(0));
        UPDRAFT_COMPARE(queue.deliverable("ffffffffffffffff", { "lab" }, {}, now).size(), std::size_t(1));
    }

    // The std machine store writes the telemetry row the Qt one did (facts sorted, compact) and keeps its limits.
    void machineStoreRowsKeepTheirFormat()
    {
        std::string err;
        const auto db = updraft::db::Database::open("sqlite://:memory:", &err);

        REQUIRE_MESSAGE(db, err.c_str());
        REQUIRE(db->execute(
            "CREATE TABLE machine_state (machine TEXT, product TEXT, received TEXT, platform TEXT, agent TEXT, host_groups TEXT, "
            "installed TEXT, channel TEXT, install_mode TEXT, ready TEXT, ready_reason TEXT, install_at TEXT, delivery TEXT)"));

        MachineStore store(*db);

        REQUIRE(store.createTables(&err));

        const ::updraft::base::Json facts = ::updraft::test::JsonOps::object(
            { { "z.n", 86400 }, { "disk.free_gb", 41.5 }, { "os.version", "macOS 27.2" }, { "ok", true } });
        const ::updraft::base::Json entry =
            ::updraft::test::JsonOps::object(
            {
                { "type", "telemetry" },
                { "machine", "00112233aabbccdd" },
                { "platform", std::string(45, 'p') },
                { "agent", "1.2.0" },
                { "host_groups", ::updraft::test::JsonOps::array({ "lab", "eu" }) },
                { "label", "Desk" },
                { "facts", facts }
            });

        REQUIRE(store.reports().storeTelemetry(entry, "2026-03-29T01:30:00Z"));

        const auto row = db->queryRow("SELECT platform, host_groups, facts FROM machine_telemetry");

        UPDRAFT_COMPARE(row->text(0), std::string(40, 'p'));
        UPDRAFT_COMPARE(row->text(1), std::string("lab,eu"));
        UPDRAFT_COMPARE(row->text(2), ::updraft::base::Json(facts).dump());
        UPDRAFT_COMPARE(db->scalar("SELECT COUNT(*) FROM telemetry_history").value(),
                        updraft::db::Value(std::int64_t(2))); // the numbers only

        ::updraft::base::Json bad = entry;

        bad.set("facts", ::updraft::test::JsonOps::object({ { "bad key", 1 } }));
        REQUIRE(!store.reports().storeTelemetry(bad, "2026-03-29T01:30:00Z"));
        bad.set("facts", ::updraft::test::JsonOps::object());
        bad.set("label", "two\nlines");
        REQUIRE(!store.reports().storeTelemetry(bad, "2026-03-29T01:30:00Z"));

        const auto one =
            store.machine("00112233aabbccdd", updraft::base::Time::parseIso("2026-03-29T01:31:00Z").value());

        UPDRAFT_COMPARE(one["label"].asString(), std::string("Desk"));
        UPDRAFT_COMPARE(one["facts"]["agent.version"].asString(), std::string("1.2.0"));
        REQUIRE(store.machine("ffffffffffffffff", updraft::base::Time::now()).isNull());
    }

    // Install reports and state snapshots land in the rows the Qt server wrote; a bad entry is skipped, not fatal.
    void reportStoreRowsKeepTheirFormat()
    {
        std::string err;
        const auto db = updraft::db::Database::open("sqlite://:memory:", &err);

        REQUIRE_MESSAGE(db, err.c_str());

        MachineStore machines(*db);
        CommandQueue commands(*db);
        ReportStore reports(*db, machines, commands);

        REQUIRE((reports.createTables(&err) && machines.createTables(&err) && commands.createTables(&err)));

        const ::updraft::base::Json entries = ::updraft::test::JsonOps::array(
            {
                ::updraft::test::JsonOps::object(
                {
                    { "machine", "00112233aabbccdd" },
                    { "product", "acme-app" },
                    { "version", "2.0.0" },
                    { "from", "1.0.0" },
                    { "outcome", "failed" },
                    { "error_code", "verify" },
                    { "automatic", true },
                    { "channel", std::string(41, 'c') }
                }),
                ::updraft::test::JsonOps::object(
                {
                    { "machine", "00112233aabbccdd" },
                    { "product", "acme-app" },
                    { "version", "not a version" },
                    { "outcome", "failed" }
                }),
                ::updraft::test::JsonOps::object(
                    {
                        { "type", "state" },
                        { "machine", "00112233aabbccdd" },
                        { "host_groups", ::updraft::test::JsonOps::array({ "lab" }) },
                        {
                            "products", ::updraft::test::JsonOps::array(
                            {
                                ::updraft::test::JsonOps::object(
                                {
                                    { "product", "acme-app" },
                                    { "installed", "1.0.0" },
                                    { "ready", "2.0.0" },
                                    { "ready_reason", "scheduled" },
                                    { "install_at", "2026-03-29T03:00:00" }
                                })
                            })
                        }
                    }),
                ::updraft::test::JsonOps::object(
                    {
                        { "type", "state" },
                        { "machine", "00112233aabbccdd" },
                        {
                            "products", ::updraft::test::JsonOps::array(
                                            {
                                                ::updraft::test::JsonOps::object(
                                                {
                                                    { "product", "acme-app" },
                                                    { "ready", "2.0.0" },
                                                    { "ready_reason", "because" }
                                                })
                                            })
                        }
                    })
            });
        const auto now = updraft::base::Time::parseIso("2026-03-29T01:30:00.250Z").value();

        UPDRAFT_COMPARE(reports.store(entries, now), 2);

        const auto row = db->queryRow("SELECT received, channel, automatic, rollback, error_code FROM reports");

        UPDRAFT_COMPARE(row->text(0), std::string("2026-03-29T01:30:00Z"));
        UPDRAFT_COMPARE(row->text(1), std::string(40, 'c'));
        UPDRAFT_COMPARE(row->integer(2), std::int64_t(1));
        UPDRAFT_COMPARE(row->integer(3), std::int64_t(0));
        UPDRAFT_COMPARE(row->text(4), std::string("verify"));

        const auto st =
            db->queryRow("SELECT host_groups, installed, ready, ready_reason, install_at FROM machine_state");

        UPDRAFT_COMPARE(st->text(0), std::string("lab"));
        UPDRAFT_COMPARE(st->text(3), std::string("scheduled"));
        UPDRAFT_COMPARE(st->text(4),
                        std::string("2026-03-29T03:00:00")); // a local time without a zone, as Qt accepted it
    }

    void policyTargetFloor()
    {
        using namespace std::chrono;
        const updraft::base::TimePoint now = updraft::base::TimePoint(hours(500000));
        updraft::PolicyTarget target;

        REQUIRE(target.nextAllowed(now) == now);

        updraft::InstallGate::Inputs in;
        in.now = now;
        in.automatic = true;
        in.publisherNext = target.nextAllowed(now);

        UPDRAFT_COMPARE(updraft::InstallGate::decide(in).reason, std::string());

        updraft::InstallSchedule schedule;
        schedule.notBefore = now + hours(3);

        target.publisher.push_back(schedule);
        REQUIRE(target.nextAllowed(now) == now + hours(3));
        REQUIRE(target.nextAllowed(now + hours(4)) == now + hours(4));
    }

    void holdRuleMerges()
    {
        using updraft::agent::HoldRule;

        struct Case
        {
            const char* oldV;
            const char* oldR;
            const char* newV;
            const char* newR;
            bool keepOld;
            bool keepSince;
            bool keepApproval;
        };

        const Case cases[] =
        {
            {
                "",
                "",
                "2.0.0",
                "approval",
                false,
                false,
                false
            }, // nothing waiting
            {
                "",
                "",
                "2.0.0",
                "rollout",
                false,
                false,
                false
            },
            {
                "2.0.0",
                "approval",
                "2.0.0",
                "window",
                false,
                true,
                true
            }, // same release, new reason
            {
                "2.0.0",
                "approval",
                "3.0.0",
                "approval",
                false,
                false,
                false
            },
            {
                "2.0.0",
                "approval",
                "3.0.0",
                "next",
                true,
                false,
                false
            }, // fetched ahead never replaces a real update
            {
                "2.0.0",
                "rollout",
                "3.0.0",
                "next",
                false,
                false,
                false
            },
            {
                "2.0.0",
                "next",
                "2.0.0",
                "approval",
                false,
                false,
                true
            }, // became this machine's update: clock restarts
            {
                "2.0.0",
                "next",
                "2.0.0",
                "rollout",
                false,
                true,
                true
            },
        };

        for (const Case& c : cases)
        {
            const auto merge = HoldRule::merge(c.oldV, c.oldR, c.newV, c.newR);
            const std::string what = std::string(c.oldV) + '/' + c.oldR + " -> " + c.newV + '/' + c.newR;

            REQUIRE_MESSAGE(
                (merge.keepOld == c.keepOld && merge.keepSince == c.keepSince && merge.keepApproval == c.keepApproval),
                what.c_str());
        }
    }

    void serverChecksTokensAndInput()
    {
        FleetServer server(CommandRig::serverOptions());
        std::string err;

        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), (err).c_str());

        const ::updraft::test::Url base(
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(server.port())));
        const std::string batch = "{\"reports\":[" + kGoodReport + "," + kBadMachine + "," + kBadOutcome + "]}";

        UPDRAFT_COMPARE(Http::request("POST", base.resolved(::updraft::test::Url("/v1/report")), "none", batch).status,
                        401);
        UPDRAFT_COMPARE(Http::request("POST", base.resolved(::updraft::test::Url("/v1/report")), "wrong", batch).status,
                        401);
        UPDRAFT_COMPARE(Http::request("POST", base.resolved(::updraft::test::Url("/v1/report")), {}, "not json").status,
                        400);

        std::string many = "{\"reports\":[";

        for (int i = 0; i < 101; ++i)
        {
            many += (i ? "," : "") + kGoodReport;
        }

        UPDRAFT_COMPARE(
            Http::request("POST", base.resolved(::updraft::test::Url("/v1/report")), {}, many + "]}").status, 413);

        const Http ok = Http::request("POST", base.resolved(::updraft::test::Url("/v1/report")), {}, batch);

        UPDRAFT_COMPARE(ok.status, 200);
        UPDRAFT_COMPARE(int(ok.body["accepted"].asInt()), 1); // the malformed ones are skipped
        UPDRAFT_COMPARE(Http::request("GET", base.resolved(::updraft::test::Url("/admin/fleet")), "agents").status,
                        401);

        const Http sum = Http::request("GET", base.resolved(::updraft::test::Url("/admin/fleet?product=acme-app")),
                                       ::updraft::test::TestAdmin::kToken);

        UPDRAFT_COMPARE(sum.status, 200);
        UPDRAFT_COMPARE(int(productSummary(sum.body)["machines"].asInt()), 1);
    }

    void summaryCountsVersionsFailuresAndQuietMachines()
    {
        FleetServer server(CommandRig::serverOptions());
        std::string err;

        REQUIRE(FleetServerTest::start(server, &err));

        const ::updraft::test::Url base(
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(server.port())));

        auto rep = [](const char* machine, const char* from, const char* version, const char* outcome,
                      const char* code = "", const char* kind = "update", const char* channel = "stable")
        {
            return ::updraft::test::TextOps::args(
                std::string(
                    R"({"machine":"%1","product":"acme-app","from":"%2","version":"%3","outcome":"%4","error_code":"%5","kind":"%6","channel":"%7","rollback":%8})"),
                {
                    machine, from, version, outcome, code, kind, channel,
                    std::string(std::string_view(kind) == "rollback" ? "true" : "false")
                });
        };

        const std::vector<std::string> reports =
        {
            rep("aaaaaaaa", "", "1.0.0", "succeeded", "", "install"),
            rep("bbbbbbbb", "", "1.0.0", "succeeded", "", "install"),
            rep("cccccccc", "", "1.0.0", "succeeded", "", "install", "beta"),
            rep("aaaaaaaa", "1.0.0", "2.0.0", "succeeded"), rep("bbbbbbbb", "1.0.0", "2.0.0", "failed", "health"),
            rep("bbbbbbbb", "2.0.0", "1.0.0", "succeeded", "", "rollback"),
            rep("cccccccc", "1.0.0", "2.0.0", "succeeded", "", "update", "beta"),
        };

        for (const std::string& one : reports)
        {
            REQUIRE(Http::request("POST", base.resolved(::updraft::test::Url("/v1/report")), {},
                                  "{\"reports\":[" + one + "]}")
                        .body["accepted"]
                        .asInt() == 1);
        }

        const ::updraft::base::Json json =
            productSummary(Http::request("GET", base.resolved(::updraft::test::Url("/admin/fleet?stale_days=7")),
                                         ::updraft::test::TestAdmin::kToken)
                               .body);

        UPDRAFT_COMPARE(int(json["machines"].asInt()), 3);
        UPDRAFT_COMPARE(json["versions"],
                        (::updraft::test::JsonOps::array(
                            {
                                ::updraft::test::JsonOps::object({ { "version", "1.0.0" }, { "machines", 1 } }),
                                ::updraft::test::JsonOps::object({ { "version", "2.0.0" }, { "machines", 2 } })
                            })));
        UPDRAFT_COMPARE(json["failures"],
                        (::updraft::test::JsonOps::array(
                        {
                            ::updraft::test::JsonOps::object(
                            { { "version", "2.0.0" }, { "error_code", "health" }, { "count", 1 } })
                        })));
        UPDRAFT_COMPARE(int(json["rollbacks"].asInt()), 1);
        UPDRAFT_COMPARE(json["newest"]["version"].asString(), std::string("2.0.0"));
        UPDRAFT_COMPARE(int(json["newest"]["attempts"].asInt()), 3);
        UPDRAFT_COMPARE(int(json["newest"]["failed"].asInt()), 1);
        REQUIRE((json["stale"].size() == 0));

        // channel filter, and "not seen for 0 days" lists every machine
        const ::updraft::base::Json beta = productSummary(
            Http::request("GET", base.resolved(::updraft::test::Url("/admin/fleet?channel=beta&stale_days=-1")),
                          ::updraft::test::TestAdmin::kToken)
                .body);

        UPDRAFT_COMPARE(int(beta["machines"].asInt()), 1);
        UPDRAFT_COMPARE(beta["stale"].size(), 1);
    }

    // install, then an update whose health check fails (rolled back automatically): three reports, none of which
    // carries a path, a user name, a host name or an error message
    void agentReportsEveryJob()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        FleetServer server(CommandRig::serverOptions());
        std::string why;
        std::string err;

        REQUIRE(FleetServerTest::start(server, &err));

        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why);
        const auto v2 = fixture.makePackage("2.0.0", { { "app.txt", "two" } }, &why);

        fixture.publish("1.0.0", v1);
        fixture.publish("2.0.0", v2);

        AgentConfig cfg = fixture.config({ CMAKE_COMMAND_PATH, "-E", "true" });
        cfg.report.url =
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/v1/report"), std::to_string(server.port()));

        ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
        cfg.report.state = false; // these tests are about job reports

        {
            TestEngine engine(cfg);

            REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());
            fixture.setPolicy(1, "1.0.0");
            REQUIRE(runUntilIdle(engine));
            UPDRAFT_TRY_COMPARE(FleetServerTest::count(server), 1, 10000);
            UPDRAFT_TRY_COMPARE(int(engine.status()["reportsQueued"].asInt()), 0, 5000); // once it has read the answer
        }

        cfg.products[0].healthCheck = { CMAKE_COMMAND_PATH, "-E", "false" };

        TestEngine engine(cfg);

        REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());
        fixture.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_TRY(!engine.busy(), 30000);
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_TRY(engine.db().pendingReportCount() == 0 && FleetServerTest::count(server) > 0, 10000);

        const ::updraft::base::Json json = productSummary(
            Http::request("GET",
                          ::updraft::test::Url(::updraft::base::Text::qtArg(
                              std::string("http://127.0.0.1:%1/admin/fleet"), std::to_string(server.port()))),
                          ::updraft::test::TestAdmin::kToken)
                .body);

        UPDRAFT_COMPARE(int(json["machines"].asInt()), 1);
        UPDRAFT_COMPARE(json["versions"], (::updraft::test::JsonOps::array(
        {
            ::updraft::test::JsonOps::object(
            { { "version", "1.0.0" }, { "machines", 1 } })
        })));
        UPDRAFT_COMPARE(json["failures"],
                        (::updraft::test::JsonOps::array(
                        {
                            ::updraft::test::JsonOps::object(
                            { { "version", "2.0.0" }, { "error_code", "health" }, { "count", 1 } })
                        })));
        UPDRAFT_COMPARE(int(json["rollbacks"].asInt()), 1);

        const std::string all = FleetServerTest::bodies(server);

        REQUIRE_MESSAGE((!mentions(all, fixture.root) && !mentions(all, ::updraft::test::Dir::homePath())),
                        all.c_str());
        REQUIRE_MESSAGE((!::updraft::base::Text::contains(all, ::updraft::test::Env::get("USER")) ||
                         ::updraft::test::Env::get("USER").empty()),
                        all.c_str());
        REQUIRE_MESSAGE(!::updraft::base::Text::contains(all, "machine-1"),
                        "the machine id itself is never sent, only a hash");
        REQUIRE_MESSAGE(!::updraft::base::Text::contains(all, "health check failed"),
                        "error messages stay on the machine; only the error code is sent");
    }

    // A snapshot of the machine travels beside the job reports, so the fleet view can say "412 machines have 2.0.0
    // downloaded, installing Saturday 02:00" before anything has installed.
    void machineStateReachesTheFleetView()
    {
        FleetServer server(CommandRig::serverOptions());
        std::string err;
        std::string why;

        REQUIRE(FleetServerTest::start(server, &err));

        Fixture fixture;

        REQUIRE(fixture.init());
        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.publish("2.0.0", fixture.makePackage("2.0.0", { { "app.txt", "two" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        AgentConfig cfg = fixture.config();
        cfg.report.url =
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/v1/report"), std::to_string(server.port()));

        ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
        cfg.hostGroups = { "lab" };

        TestEngine engine(cfg);

        REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());

        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));

        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        engine.setClock(clock);
        REQUIRE(runUntilIdle(engine));

        // 2.0.0 is published for Saturday 03:00
        fixture.channelExtra = R"(,"install_at":"2026-12-19T03:00")";
        fixture.policyFormat = 2;
        fixture.setPolicy(2, "2.0.0", "1.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_TRY(engine.db().pendingReportCount() == 0, 10000);

        const ::updraft::base::Json json = productSummary(
            Http::request("GET",
                          ::updraft::test::Url(::updraft::base::Text::qtArg(
                              std::string("http://127.0.0.1:%1/admin/fleet"), std::to_string(server.port()))),
                          ::updraft::test::TestAdmin::kToken)
                .body);

        UPDRAFT_COMPARE(int(json["machines"].asInt()), 1);
        UPDRAFT_COMPARE(json["versions"], (::updraft::test::JsonOps::array(
        {
            ::updraft::test::JsonOps::object(
            { { "version", "1.0.0" }, { "machines", 1 } })
        })));
        UPDRAFT_COMPARE(json["ready"],
                        (::updraft::test::JsonOps::array(
                        {
                            ::updraft::test::JsonOps::object(
                            { { "version", "2.0.0" }, { "reason", "scheduled" }, { "machines", 1 } })
                        })));

        const ::updraft::base::Json sched = json["scheduled"];

        UPDRAFT_COMPARE(sched.size(), 1);
        UPDRAFT_COMPARE(::updraft::test::DateTime::fromString(sched[0]["install_at"].asString(),
                                                              ::updraft::test::DateTime::ISODate),
                        ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 19), ::updraft::test::Time(3, 0)));

        // nothing changed: asking again sends nothing
        const int bodies = FleetServerTest::count(server);

        REQUIRE(runUntilIdle(engine));
        ::updraft::test::Wait::wait(300);
        UPDRAFT_COMPARE(FleetServerTest::count(server), bodies);

        // it installs when its time comes: the snapshot follows and the "ready" row goes away
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 19), ::updraft::test::Time(3, 5));
        engine.reevaluate();
        UPDRAFT_TRY(!engine.busy() && fixture.installed(engine.db()) == "2.0.0", 30000);
        UPDRAFT_TRY(engine.db().pendingReportCount() == 0 && FleetServerTest::count(server) > 0, 10000);

        const ::updraft::test::Url fleetUrl(::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/admin/fleet"),
                                                                         std::to_string(server.port())));

        UPDRAFT_TRY(
            !productSummary(Http::request("GET", fleetUrl, ::updraft::test::TestAdmin::kToken).body).contains("ready"),
            5000);

        const ::updraft::base::Json after = productSummary(
            Http::request("GET",
                          ::updraft::test::Url(::updraft::base::Text::qtArg(
                              std::string("http://127.0.0.1:%1/admin/fleet"), std::to_string(server.port()))),
                          ::updraft::test::TestAdmin::kToken)
                .body);

        UPDRAFT_COMPARE(after["versions"], (::updraft::test::JsonOps::array(
        {
            ::updraft::test::JsonOps::object(
            { { "version", "2.0.0" }, { "machines", 1 } })
        })));

        // what the snapshot carries: no paths, names or the machine id itself
        const std::string all = FleetServerTest::bodies(server);

        REQUIRE((::updraft::base::Text::contains(all, "\"type\":\"state\"") &&
                 ::updraft::base::Text::contains(all, "\"host_groups\":[\"lab\"]")));
        REQUIRE_MESSAGE((!mentions(all, fixture.root) && !mentions(all, ::updraft::test::Dir::homePath()) &&
                         !::updraft::base::Text::contains(all, "machine-1")),
                        all.c_str());

        // the CLI prints it
        const auto result =
            ctl(
            {
                "fleet", "status", "--server",
                ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(server.port()))
            });

        REQUIRE_MESSAGE(result.first == 0, (result.second).c_str());
    }

    void theServerRefusesMalformedSnapshots()
    {
        FleetServer server(CommandRig::serverOptions());
        std::string err;

        REQUIRE(FleetServerTest::start(server, &err));

        const ::updraft::test::Url url(
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/v1/report"), std::to_string(server.port())));

        auto post = [&](const std::string& state)
        {
            return int(Http::request("POST", url, {}, "{\"reports\":[" + state + "]}").body["accepted"].asInt());
        };

        const std::string good =
            R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","installed":"1.0.0","ready":"2.0.0","ready_reason":"scheduled","install_at":"2026-12-19T03:00:00Z"}]})";

        UPDRAFT_COMPARE(post(good), 1);
        UPDRAFT_COMPARE(post(R"({"type":"state","machine":"zz","products":[{"product":"a"}]})"), 0); // bad machine
        UPDRAFT_COMPARE(post(R"({"type":"state","machine":"0123456789abcdef","products":[]})"),
                        1); // its last one was removed
        UPDRAFT_COMPARE(post(R"({"type":"state","machine":"0123456789abcdef"})"), 0);

        const ::updraft::test::Url admin(
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/admin/"), std::to_string(server.port())));
        const auto machines = Http::request("GET", admin.resolved(::updraft::test::Url("machines")),
                                            ::updraft::test::TestAdmin::kToken, {})
                                  .body["machines"];

        UPDRAFT_COMPARE(machines.size(), std::size_t(1)); // still there, with nothing on it
        UPDRAFT_COMPARE(machines[0]["products"].size(), std::size_t(0));
        UPDRAFT_COMPARE(
            Http::request("GET", admin.resolved(::updraft::test::Url("fleet")), ::updraft::test::TestAdmin::kToken, {})
                .body["products"]
                .size(),
            std::size_t(0));
        UPDRAFT_COMPARE(
            post(
                R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","ready":"2.0.0","ready_reason":"whenever"}]})"),
            0); // bad reason
        UPDRAFT_COMPARE(
            post(
                R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","ready":"x","ready_reason":"window"}]})"),
            0); // bad version
        UPDRAFT_COMPARE(
            post(
                R"({"type":"state","machine":"0123456789abcdef","host_groups":["has space"],"products":[{"product":"a"}]})"),
            0); // bad group
        UPDRAFT_COMPARE(
            post(
                R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","ready":"2.0.0","ready_reason":"window","install_at":"later"}]})"),
            0);
        UPDRAFT_COMPARE(
            post(
                R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","installed":"1.0.0","delivery":"vendor","ready":"2.0.0","ready_reason":"attended"}]})"),
            1);
        UPDRAFT_COMPARE(
            post(R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","delivery":"smuggled"}]})"),
            0);
    }

    // What was chosen from the catalogue, and what people ask for.
    void softwareReports()
    {
        FleetServer server(CommandRig::serverOptions());
        std::string err;

        REQUIRE(FleetServerTest::start(server, &err));

        const ::updraft::test::Url root(
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/"), std::to_string(server.port())));

        const auto post = [&](const std::string& rest)
        {
            return int(Http::request("POST", root.resolved(::updraft::test::Url("v1/report")), {},
                                     R"({"reports":[{"machine":"0123456789abcdef",)" + rest + "}]}")
                           .body["accepted"]
                           .asInt());
        };

        const auto get = [&](const char* what)
        {
            return Http::request("GET", root.resolved(::updraft::test::Url(std::string("admin/") + what)),
                                 ::updraft::test::TestAdmin::kToken, {})
                .body;
        };

        CHECK_EQ(post(R"("type":"state","products":[])"), 1);
        CHECK_EQ(
            post(
                R"("type":"software","catalog":7,"manager":"brew","packages":[{"id":"cow","kind":"system","version":"1.0","by":"person","path":"/x"}])"),
            1);

        const auto mine = get("machines")["machines"][0]["software"];

        CHECK_EQ(mine["catalog"].asInt(), 7);
        CHECK_EQ(mine["packages"][0].dump(),
                 R"({"by":"person","id":"cow","kind":"system","version":"1.0"})"); // nothing it was not asked for

        for (
            const char* bad :
            {
                R"("type":"software","catalog":7,"manager":"pip","packages":[])",
                R"("type":"software","manager":"","packages":[])", R"("type":"software","catalog":7,"manager":""})",
                R"("type":"software","catalog":7,"manager":"","packages":[{"id":"../x","kind":"release","version":"1","by":"person"}])",
                R"("type":"software","catalog":7,"manager":"","packages":[{"id":"a","kind":"release","version":"1","by":"pat"}])",
                R"("type":"software","catalog":7,"manager":"","packages":[{"id":"a","kind":"release","version":"1","by":"fleet"},{"id":"a","kind":"release","version":"1","by":"fleet"}])"
            })
        {
            CHECK_MESSAGE(post(bad) == 0, bad);
        }

        CHECK_EQ(post(R"("type":"software_request","package":"cad","note":"for the drawings")"), 1);
        CHECK_EQ(post(R"("type":"software_request","package":"cad","note":"please")"), 1);
        CHECK_EQ(post(R"("type":"software_request","package":"a b")"), 0);

        const std::string longNote = R"("type":"software_request","package":"x","note":")" + std::string(301, 'n') +
                                     "\""; // MSVC: not inside the macro

        CHECK_EQ(post(longNote), 0);

        const auto asked = get("software-requests")["requests"];

        REQUIRE_EQ(asked.size(), 1);
        CHECK_EQ(asked[0]["note"].asString(), "please");

        for (int i = 0; i < 60; ++i)
        {
            post(R"("type":"software_request","package":"p)" + std::to_string(i) + "\"");
        }

        CHECK_EQ(get("software-requests")["requests"].size(), 50);
    }

    // Offline: reports wait in the state database, oldest first, at most 100; nothing is queued when reporting is off.
    void reportsWaitWhileTheServerIsDown()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        std::string err;
        std::uint16_t port = 0;

        {
            FleetServer probe(CommandRig::serverOptions());

            REQUIRE(FleetServerTest::start(probe, &err));
            port = probe.port();
        } // closed again: nothing listens on `port` now

        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why);

        fixture.publish("1.0.0", v1);
        fixture.setPolicy(1, "1.0.0");

        AgentConfig cfg = fixture.config();
        cfg.report.url =
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/v1/report"), std::to_string(port));
        cfg.report.state = false; // these tests are about job reports
        TestEngine engine(cfg);

        REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(engine));                                                       // install
        REQUIRE_MESSAGE(engine.install("acme-app", "1.0.0", &engineErr), engineErr.c_str()); // repair: a second report
        UPDRAFT_TRY(!engine.busy(), 30000);
        UPDRAFT_TRY_COMPARE(engine.db().pendingReportCount(), 2, 5000);
        ::updraft::test::Wait::wait(200);
        UPDRAFT_COMPARE(int(engine.status()["reportsQueued"].asInt()), 2);

        FleetServer server(CommandRig::serverOptions(port));

        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), (err).c_str());
        ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
        REQUIRE(runUntilIdle(engine)); // the next check sends what waited
        UPDRAFT_TRY_COMPARE(engine.db().pendingReportCount(), 0, 10000);
        UPDRAFT_COMPARE(FleetServerTest::count(server), 1);

        const ::updraft::base::Json sent = ::updraft::test::JsonOps::parse(server.receivedBodies().front())["reports"];

        UPDRAFT_COMPARE(sent.size(), 2);
        REQUIRE(sent[0]["automatic"].asBool());  // oldest first: the policy's install ...
        REQUIRE(!sent[1]["automatic"].asBool()); // ... then the manual one

        // the cap
        for (int i = 0; i < 105; ++i)
        {
            REQUIRE(engine.db().queueReport("{\"n\":" + std::to_string(i) + "}", 100));
        }

        UPDRAFT_COMPARE(engine.db().pendingReportCount(), 100);
        UPDRAFT_COMPARE(engine.db().pendingReports(1).at(0).second,
                        std::string("{\"n\":5}")); // the five oldest were dropped
    }

    // The console API: telemetry in, machines / detail / history / rules / compliance out; bad input changes nothing.
    void consoleApiStoresTelemetryAndEvaluatesRules()
    {
        FleetServer server(CommandRig::serverOptions());
        std::string err;

        REQUIRE(FleetServerTest::start(server, &err));

        const ::updraft::test::Url base(
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(server.port())));

        auto get = [&](const std::string& path, const std::string& token = ::updraft::test::TestAdmin::kToken)
        {
            return Http::request("GET", base.resolved(::updraft::test::Url(path)), token);
        };

        auto send = [&](const std::string& method, const std::string& path, const std::string& body)
        {
            // as Qt's client sent it: no content type given, so a form's
            const auto result = updraft::test::Fetch::run(
                method == "PUT" ? "PUT" : "POST", base.resolved(::updraft::test::Url(path)).toString(),
                ::updraft::test::TestAdmin::kToken, body, "application/x-www-form-urlencoded");
            return Http
            {
                result.status,
                ::updraft::test::JsonOps::parse(result.body)
            };
        };

        auto report = [&](const std::string& entry)
        {
            return int(Http::request("POST", base.resolved(::updraft::test::Url("/v1/report")), {},
                                     "{\"reports\":[" + entry + "]}")
                           .body["accepted"]
                           .asInt());
        };

        UPDRAFT_COMPARE(get("/admin/machines", "wrong").status, 401);
        UPDRAFT_COMPARE(get("/admin/rules", "").status, 401);
        UPDRAFT_COMPARE(get("/admin/machines/zz").status, 404);

        const std::string rules = R"({"rules":[
            {"id":"disk","title":"At least 10 GB free","fact":"disk.free_gb","op":"ge","value":10},
            {"id":"agent","title":"Agent 1.0 or newer","fact":"agent.version","op":"version_ge","value":"1.0.0"}]})";

        UPDRAFT_COMPARE(send("PUT", "/admin/rules", rules).status, 200);
        UPDRAFT_COMPARE(get("/admin/rules").body["rules"].size(), 2);

        // a bad rule set is refused whole: the old rules stay
        UPDRAFT_COMPARE(
            send("PUT", "/admin/rules", R"({"rules":[{"id":"x","title":"t","fact":"f","op":"nope"}]})").status, 400);
        UPDRAFT_COMPARE(
            send(
                "PUT", "/admin/rules",
                R"({"rules":[{"id":"d","title":"t","fact":"f","op":"present"},{"id":"d","title":"t","fact":"f","op":"present"}]})")
                .status,
            400);
        UPDRAFT_COMPARE(get("/admin/rules").body["rules"].size(), 2);

        const std::string good =
            R"({"type":"telemetry","machine":"0123456789abcdef0123456789abcdef","platform":"macos-arm64","agent":"0.1.0","host_groups":["lab"],"label":"Build Mac","hostname":"build-1","check_interval_minutes":60,"facts":{"disk.free_gb":4.5,"agent.uptime_s":120,"os.version":"macOS 27"}})";

        UPDRAFT_COMPARE(report(good), 1);
        UPDRAFT_COMPARE(
            report(R"({"type":"telemetry","machine":"0123456789abcdef0123456789abcdef","facts":{"nested":{"a":1}}})"),
            0); // not a scalar
        UPDRAFT_COMPARE(report(R"({"type":"telemetry","machine":"zz","facts":{}})"), 0);
        UPDRAFT_COMPARE(
            report(R"({"type":"telemetry","machine":"0123456789abcdef0123456789abcdef","facts":{"bad key":1}})"), 0);
        UPDRAFT_COMPARE(
            report(R"({"type":"telemetry","machine":"0123456789abcdef0123456789abcdef","label":"a\nb","facts":{}})"),
            0);

        const ::updraft::base::Json machines = get("/admin/machines").body["machines"];

        UPDRAFT_COMPARE(machines.size(), 1);

        const ::updraft::base::Json machine = machines[0];

        UPDRAFT_COMPARE(machine["label"].asString(), std::string("Build Mac"));
        UPDRAFT_COMPARE(machine["presence"].asString(), std::string("Online"));
        UPDRAFT_COMPARE(int(machine["compliance"]["pass"].asInt()),
                        0); // agent 0.1.0 is not >= 1.0.0, and disk 4.5 < 10
        UPDRAFT_COMPARE(int(machine["compliance"]["fail"].asInt()), 2);

        const ::updraft::base::Json detail = get("/admin/machines/0123456789abcdef0123456789abcdef").body;

        UPDRAFT_COMPARE(detail["facts"]["disk.free_gb"].asNumber(), 4.5);
        REQUIRE(::updraft::base::Text::contains(detail["findings"][0]["evidence"].asString(), "disk.free_gb"));

        const ::updraft::base::Json points =
            get("/admin/machines/0123456789abcdef0123456789abcdef?history=disk.free_gb").body["points"];

        UPDRAFT_COMPARE(points.size(), 1);

        // load facts keep a history like any other number, and the job list and script text need somebody signed in
        for (const char* cpu : { "12.5", "40" })
        {
            UPDRAFT_COMPARE(
                report(
                    std::string(
                        R"({"type":"telemetry","machine":"0123456789abcdef0123456789abcdef","agent":"0.1.0","facts":{"disk.free_gb":4.5,"cpu.percent":)") +
                    cpu + R"(,"memory.used_gb":6.25,"memory.total_gb":16,"disk.used_gb":120.5,"disk.total_gb":250}})"),
                1);
        }

        const ::updraft::base::Json cpuPoints =
            get("/admin/machines/0123456789abcdef0123456789abcdef?history=cpu.percent").body["points"];

        UPDRAFT_COMPARE(cpuPoints.size(), 2);
        UPDRAFT_COMPARE(cpuPoints[1]["value"].asNumber(), 40.0);
        UPDRAFT_COMPARE(
            get("/admin/machines/0123456789abcdef0123456789abcdef").body["facts"]["memory.total_gb"].asNumber(), 16.0);
        UPDRAFT_COMPARE(get("/admin/jobs", "").status, 401);
        UPDRAFT_COMPARE(get("/admin/jobs").status, 200);
        UPDRAFT_COMPARE(get("/admin/jobs").body["jobs"].size(), 0);
        UPDRAFT_COMPARE(get("/admin/jobs?machine=0123456789abcdef0123456789abcdef").status, 200);
        UPDRAFT_COMPARE(get("/admin/jobs?machine=NOT-HEX").status, 400);
        UPDRAFT_COMPARE(get("/admin/commands/cmd-none/script", "").status, 401);
        UPDRAFT_COMPARE(get("/admin/commands/cmd-none/script").status, 404);

        const ::updraft::base::Json comp = get("/admin/compliance").body;

        UPDRAFT_COMPARE(int(comp["machines"].asInt()), 1);
        UPDRAFT_COMPARE(comp["rules"][0]["failing"].size(), 1);
    }

    // Telemetry is opt-in, and the host name and label only go out with identify.
    void agentSendsTelemetryOnlyWhenOptedIn()
    {
        FleetServer server(CommandRig::serverOptions());
        std::string err;
        std::string why;

        REQUIRE(FleetServerTest::start(server, &err));

        Fixture fixture;

        REQUIRE(fixture.init());
        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        AgentConfig cfg = fixture.config();
        cfg.report.url =
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/v1/report"), std::to_string(server.port()));

        ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
        cfg.report.label = "Front desk";

        {
            // off by default: no telemetry entry
            TestEngine engine(cfg);

            REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());
            REQUIRE(runUntilIdle(engine));
            UPDRAFT_TRY(engine.db().pendingReportCount() == 0 && FleetServerTest::count(server) > 0, 10000);
            REQUIRE(!::updraft::base::Text::contains(FleetServerTest::bodies(server), "telemetry"));
        }

        server.clearReceivedBodies();
        cfg.report.telemetry = true;

        {
            // on, anonymous
            TestEngine engine(cfg);

            REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());
            REQUIRE(runUntilIdle(engine));
            UPDRAFT_TRY(engine.db().pendingReportCount() == 0 &&
                            ::updraft::base::Text::contains(FleetServerTest::bodies(server), "telemetry"),
                        10000);

            const std::string all = FleetServerTest::bodies(server);

            REQUIRE_MESSAGE((::updraft::base::Text::contains(all, "disk.free_gb") &&
                             ::updraft::base::Text::contains(all, "agent.version")),
                            all.c_str());
            REQUIRE_MESSAGE((!::updraft::base::Text::contains(all, "Front desk") &&
                             !::updraft::base::Text::contains(all, "hostname")),
                            all.c_str());

            for (const char* fact : { "memory.used_gb", "memory.total_gb", "disk.used_gb", "disk.total_gb" })
            {
                REQUIRE_MESSAGE(::updraft::base::Text::contains(all, fact), all.c_str());
            }
        }

        server.clearReceivedBodies();
        cfg.report.identify = true;
        cfg.stateDir =
            (fixture.root + "/state2"); // a fresh agent, so the once-per-interval throttle does not hold it back
        ::updraft::test::Dir().mkpath(cfg.stateDir);
        REQUIRE(writeFile(cfg.stateDir + "/machine.json",
                          ::updraft::test::readAll(fixture.config().stateDir + "/machine.json"))); // the same machine

        TestEngine engine(cfg);

        REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_TRY(engine.db().pendingReportCount() == 0 &&
                        ::updraft::base::Text::contains(FleetServerTest::bodies(server), "hostname"),
                    10000);
        REQUIRE(::updraft::base::Text::contains(FleetServerTest::bodies(server), "Front desk"));
        REQUIRE(!::updraft::base::Text::contains(FleetServerTest::bodies(server),
                                                 "\"computer\"")); // its own switch (report.details)
        server.clearReceivedBodies();
        cfg.report.details = true;
        cfg.stateDir = fixture.root + "/state3";
        ::updraft::test::Dir().mkpath(cfg.stateDir);
        REQUIRE(writeFile(cfg.stateDir + "/machine.json",
                          ::updraft::test::readAll(fixture.config().stateDir + "/machine.json")));

        TestEngine told(cfg);

        REQUIRE_MESSAGE(told.start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(told));
        UPDRAFT_TRY(::updraft::base::Text::contains(FleetServerTest::bodies(server), "\"computer\""), 10000);
    }

    // Posture has its own opt-in: never collected without it, sent alone without telemetry, and in the same entry with
    // it.
    void agentSendsPostureOnlyWhenOptedIn()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        for (const bool telemetry : { false, true })
        {
            for (const bool posture : { false, true })
            {
                FleetServer server(CommandRig::serverOptions());
                std::string err;

                REQUIRE(FleetServerTest::start(server, &err));

                AgentConfig cfg = fixture.config();
                cfg.stateDir = fixture.root + "/posture" + std::to_string(int(telemetry)) +
                               std::to_string(int(posture)); // fresh: not held back by the last one

                ::updraft::test::Dir().mkpath(cfg.stateDir);
                cfg.report.url = "http://127.0.0.1:" + std::to_string(server.port()) + "/v1/report";
                ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
                cfg.report.telemetry = telemetry;
                cfg.report.posture = posture;

                std::atomic<int> collected{ 0 };
                TestEngine engine(cfg);

                const auto collect = [&](const PostureCollector::Cancelled&)
                {
                    ++collected;

                    Posture otherPosture;
                    otherPosture.facts["security.firewall"] = PostureFact::unknown("permission");
                    otherPosture.bootedAt = ::updraft::base::Time::now() - std::chrono::hours(1);

                    return otherPosture;
                };

                engine.machine().posture = collect;
                REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());
                REQUIRE(runUntilIdle(engine));

                const auto sent = [&](const char* what)
                {
                    return ::updraft::base::Text::contains(FleetServerTest::bodies(server), what);
                };

                UPDRAFT_TRY(engine.db().pendingReportCount() == 0 && FleetServerTest::count(server) > 0 &&
                                (sent("\"telemetry\"") || !(telemetry || posture)),
                            10000);
                UPDRAFT_COMPARE(collected.load(), posture ? 1 : 0);
                UPDRAFT_COMPARE(sent("security.firewall.reason"), posture);
                UPDRAFT_COMPARE(sent("os.last_boot"), posture);
                UPDRAFT_COMPARE(sent("disk.free_gb"), telemetry);
                UPDRAFT_COMPARE(sent("os.kernel"), telemetry);
            }
        }
    }

    // Disks have an opt-in of their own, and turned off again the server is told to forget them, once.
    void agentSendsDisksOnlyWhenOptedIn()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        FleetServer server(CommandRig::serverOptions());
        std::string err;

        REQUIRE(FleetServerTest::start(server, &err));

        AgentConfig cfg = fixture.config();
        cfg.report.url = "http://127.0.0.1:" + std::to_string(server.port()) + "/v1/report";

        ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
        cfg.report.telemetry = true;

        std::atomic<int> collected{ 0 };

        const auto sent = [&](const char* what)
        {
            return ::updraft::base::Text::contains(FleetServerTest::bodies(server), what);
        };

        const auto run = [&](bool disks, const char* until)
        {
            server.clearReceivedBodies();
            cfg.report.disks = disks;

            TestEngine engine(cfg);

            const auto collect = [&](const DiskCollector::Cancelled&)
            {
                ++collected;

                DiskReport report;

                report.add("/srv/secret name", false, 100, 40);
                return report;
            };

            engine.machine().disks = collect;
            REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());
            REQUIRE(runUntilIdle(engine));
            UPDRAFT_TRY(engine.db().pendingReportCount() == 0 && (!until || sent(until)), 10000);
        };

        run(false, nullptr);
        UPDRAFT_COMPARE(collected.load(), 0);
        REQUIRE(!sent("\"disks\""));
        run(true, "secret name");
        UPDRAFT_COMPARE(collected.load(), 1);
        run(false, "\"disks\"");
        REQUIRE(!sent("secret name"));
        run(false, nullptr);
        REQUIRE(!sent("\"disks\""));
    }

    // Accounts: reported only when opted in, changed by a signed command only when the owner allows that, and told at
    // once afterwards.
    void agentTellsAndChangesAccountsOnlyWhenAllowed()
    {
        struct Fake : AccountSystem
        {
            explicit Fake(std::string& l)
                : locked(l)
            {}

            AccountReport read() override
            {
                AccountReport report;

                for (const char* n : { "anna", "bob" })
                {
                    report.add({ n, locked == n ? Is::No : Is::Yes, Is::Yes, {}, AccountReport::Fixed::No });
                }

                return report;
            }

            std::string apply(const Change& c) override
            {
                locked = c.name;
                return {};
            }

            std::string& locked;
        };

        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        std::string locked;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        FleetServer server(CommandRig::serverOptions());

        REQUIRE_MESSAGE(FleetServerTest::start(server, &why), why);

        AgentConfig cfg = fixture.config();
        const std::string base = "http://127.0.0.1:" + std::to_string(server.port());
        cfg.report.url = base + "/v1/report";

        ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
        cfg.report.commands = true;

        const std::string me = CommandRig::machineHashOf(cfg);

        const auto send = [&](std::int64_t serial, const char* name)
        {
            auto approved = CommandRig::approvedFor(serial, me, fleet::CommandAction::LocalAccount);
            approved.localAccount = { fleet::AccountChange::Op::Lock, name };

            UPDRAFT_COMPARE(Http::request("POST", ::updraft::test::Url(base + "/admin/commands"),
                                          ::updraft::test::TestAdmin::kToken, fixture.sign(approved))
                                .status,
                            200);
        };

        const auto run = [&](bool allowed, bool told, const char* until)
        {
            server.clearReceivedBodies();
            cfg.accountsEnabled = allowed;
            cfg.report.accounts = told;

            TestEngine engine(cfg);

            const auto make = [&](const auto&)
            {
                return std::make_unique<Fake>(locked);
            };

            engine.machine().useAccounts(make);
            REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());

            const auto done = [&]
            {
                engine.checkNow();
                ::updraft::test::Wait::wait(100);
                return ::updraft::base::Text::contains(FleetServerTest::bodies(server), until);
            };

            const bool came = ::updraft::test::Wait::waitFor(done, 15000);

            REQUIRE_MESSAGE(came, FleetServerTest::bodies(server));
        };

        send(1, "anna");
        run(false, false, "accounts-off");
        REQUIRE(locked.empty());
        REQUIRE(!::updraft::base::Text::contains(FleetServerTest::bodies(server), "anna")); // nor is any account named
        send(2, "anna");
        run(true, true, "\"enabled\":\"no\"");
        UPDRAFT_COMPARE(locked, std::string("anna"));
        send(3, "bob");
        run(true, false, "last-admin"); // it is the last one now
        UPDRAFT_COMPARE(locked, std::string("anna"));
    }

    // server (relay) -> agent: a command signed by the publisher installs; forged, replayed, expired and foreign ones
    // do nothing A desktop command takes a place at the relay when it is queued, not when it is refused, and not for
    // longer than a day.
    void desktopCommandsHoldAPlaceOnlyOnceQueued()
    {
        FleetServer::Options options = CommandRig::serverOptions();
        options.desk.on = true;
        FleetServer server(options);
        std::string err;

        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), err);

        const auto somebody = ::updraft::test::Operator::everything();
        const ::updraft::test::Url base(
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(server.port())));

        const auto post = [&](const fleet::Command& c)
        {
            return Http::request("POST", base.resolved(::updraft::test::Url("/admin/commands")),
                                 ::updraft::test::TestAdmin::kToken, ::updraft::test::Operators::sign(c, somebody))
                .status;
        };

        const auto make = [&](int minutes)
        {
            fleet::DesktopGrant grant;
            grant.session = fleet::DesktopGrant::newSession();
            grant.viewerKey = ::updraft::base::Crypto::randomBytes(32);
            grant.relay = "wss://fleet.example.com:8445";
            const auto desktop = fleet::CommandBuilder::buildDesktop(grant, std::string(32, 'a'),
                                                                     ::updraft::base::Time::now(), 0, minutes);

            REQUIRE_MESSAGE(desktop.command, desktop.error);
            return *desktop.command;
        };

        const fleet::Command first = make(15);

        UPDRAFT_COMPARE(post(first), 200);
        UPDRAFT_COMPARE(server.desk().sessions(), std::size_t(1));

        for (int i = 0; i < 40; ++i)
        {
            // the same serial again: not queued, so no place either
            fleet::Command command = make(15);
            command.serial = first.serial;

            UPDRAFT_COMPARE(post(command), 400);
        }

        UPDRAFT_COMPARE(server.desk().sessions(), std::size_t(1));
        UPDRAFT_COMPARE(post(first), 400); // sent twice: the live one keeps its place
        UPDRAFT_COMPARE(server.desk().sessions(), std::size_t(1));

        fleet::Command far = make(48 * 60);
        far.serial = first.serial + 1;

        UPDRAFT_COMPARE(post(far), 400);

        fleet::Command second = make(15);
        second.serial = first.serial + 2;

        UPDRAFT_COMPARE(post(second), 200);
        UPDRAFT_COMPARE(server.desk().sessions(), std::size_t(2));
    }

    void approvedCommandsReachTheAgentAndOnlyValidOnesRun()
    {
        FleetServer server(CommandRig::serverOptions());
        std::string err;
        std::string why;

        REQUIRE(FleetServerTest::start(server, &err));

        Fixture fixture;

        REQUIRE(fixture.init());
        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.publish("2.0.0", fixture.makePackage("2.0.0", { { "app.txt", "two" } }, &why));
        fixture.publish("3.0.0", fixture.makePackage("3.0.0", { { "app.txt", "three" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        AgentConfig cfg = fixture.config();
        cfg.report.url =
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/v1/report"), std::to_string(server.port()));

        ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
        cfg.report.state = false;
        cfg.report.commands = true;

        const ::updraft::test::Url base(
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(server.port())));

        auto post = [&](const std::string& envelope)
        {
            return Http::request("POST", base.resolved(::updraft::test::Url("/admin/commands")),
                                 ::updraft::test::TestAdmin::kToken, envelope);
        };

        const std::string me = CommandRig::machineHashOf(cfg);

        TestEngine engine(cfg);

        REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));

        // the server takes only well-formed envelopes
        UPDRAFT_COMPARE(post("not json").status, 400);
        UPDRAFT_COMPARE(post(R"({"payload":"e30=","signature":"x"})").status, 400);

        // not for this machine, forged (wrong key), expired: the server relays what it can route; the agent refuses all
        // three
        const auto other = ::updraft::test::Operator::everything();
        auto expired = installCommand(3, "3.0.0", me);
        expired.issued = updraft::base::Time::now() - std::chrono::hours(48);
        expired.expires = expired.issued + std::chrono::minutes(1);

        UPDRAFT_COMPARE(post(fixture.sign(installCommand(1, "3.0.0", "0000000000000000"))).status, 200);
        UPDRAFT_COMPARE(post(::updraft::test::Operators::sign(installCommand(2, "3.0.0", me), other)).status, 200);
        UPDRAFT_COMPARE(post(fixture.sign(expired)).status, 400); // the relay drops an already expired one
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(fixture.lastSerial(engine.db()), std::int64_t(0)); // none of those counted

        // the genuine one installs, and its result reaches the server
        UPDRAFT_COMPARE(post(fixture.sign(installCommand(10, "2.0.0", me))).status, 200);
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_TRY_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"), 30000);
        UPDRAFT_TRY(!engine.busy(), 30000);
        UPDRAFT_COMPARE(fixture.lastSerial(engine.db()), std::int64_t(10));

        ::updraft::base::Json cmds = Http::request("GET", base.resolved(::updraft::test::Url("/admin/commands")),
                                                   ::updraft::test::TestAdmin::kToken)
                                         .body;

        UPDRAFT_TRY((cmds = Http::request("GET", base.resolved(::updraft::test::Url("/admin/commands")),
                                          ::updraft::test::TestAdmin::kToken)
                                .body,
                     [&]
                     {
                         for (const ::updraft::base::Json& v : cmds["commands"])
                         {
                             if (v["id"].asString() == "cmd-10")
                             {
                                 return int(v["applied"].asInt()) == 1;
                             }
                         }

                         return false;
                     }()),
                    10000);

        // replay: the same serial again, and an older one, are ignored even though they are validly signed
        UPDRAFT_COMPARE(post(fixture.sign(installCommand(10, "3.0.0", me, "cmd-replay"))).status,
                        400); // duplicate serial at the relay
        UPDRAFT_COMPARE(post(fixture.sign(installCommand(5, "3.0.0", me))).status, 200);
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.lastSerial(engine.db()), std::int64_t(10)); // serial 5 never ran

        for (const ::updraft::base::Json& h : engine.history(50))
        {
            REQUIRE(h["version"].asString() != "3.0.0");
        }

        // a fast push does not outlive the signed policy: the next check puts the machine back to what the policy says
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
    }

    // Signed job commands, relayed and verified like any other, pause, resume and stop a script the fleet started; the
    // script's own result says paused, then started, then ends cancelled.
    void approvedJobCommandsPauseResumeAndStopAScript()
    {
#ifdef _WIN32
        const struct
        {
            std::string interpreter;
            std::string body;
        } kLoop{ "powershell", "for ($i = 0; $i -lt 1200; $i++) { \"tick $i\"; Start-Sleep -Milliseconds 100 }\n" };
#else
        const struct
        {
            std::string interpreter;
            std::string body;
        } kLoop{ "sh", "i=0\nwhile [ $i -lt 1200 ]; do echo tick $i; i=$((i+1)); sleep 0.1; done\n" };
#endif
        CommandRig r;

        REQUIRE(r.init());
        r.cfg.scripts.enabled = true;
        r.cfg.scripts.interpreters = { kLoop.interpreter };

        std::atomic<int> hoursAhead
        {
            0
        }; // the engine's clock, moved on by hand for the pause's time limit (outlives the engine)

        TestEngine engine(r.cfg);

        const auto clock = [&hoursAhead]
        {
            return updraft::base::Time::now() + std::chrono::hours(hoursAhead.load());
        };

        engine.setClock(clock);
        engine.work().setCheckEvery(std::chrono::milliseconds(50));
        REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(engine));

        using Op = updraft::fleet::JobControl::Op;

        auto run = CommandRig::approvedFor(0, r.me, updraft::fleet::CommandAction::RunScript);
        run.script.interpreter = kLoop.interpreter;
        run.script.body = kLoop.body; // a tick every 0.1 s for two minutes
        run.script.timeoutSec = 600;
        const std::string script = r.send(run);

        REQUIRE(!script.empty());

        const auto done = [&]
        {
            return workFor(engine, script)["state"].asString() == "running";
        };

        REQUIRE(r.until(engine, done));
        UPDRAFT_TRY_COMPARE(r.result(script)["code"].asString(), std::string("started"), 10000);

        const std::string pause = r.job(Op::Pause, script);

        const auto isScriptPaused = [&]
        {
            return workFor(engine, script)["state"].asString() == "paused";
        };

        REQUIRE(r.until(engine, isScriptPaused));
        UPDRAFT_TRY_COMPARE(r.result(script)["code"].asString(), std::string("paused"), 10000);
        REQUIRE(!r.result(script)["final"].asBool());
        UPDRAFT_TRY_COMPARE(r.result(pause)["outcome"].asString(), std::string("applied"), 10000);

        const std::string again = r.job(Op::Pause, script); // already paused: the agent says so

        const auto isAgainRefused = [&]
        {
            return r.result(again)["outcome"].asString() == "refused";
        };

        REQUIRE(r.until(engine, isAgainRefused));
        UPDRAFT_COMPARE(r.result(again)["code"].asString(), std::string("already-paused"));

        r.job(Op::Resume, script);

        const auto isScriptRunning = [&]
        {
            return workFor(engine, script)["state"].asString() == "running";
        };

        REQUIRE(r.until(engine, isScriptRunning));
        UPDRAFT_TRY_COMPARE(r.result(script)["code"].asString(), std::string("started"), 10000);

        // a pause lasts no longer than the command that asked for it (an hour here): then the script goes on by itself
        r.job(Op::Pause, script);

        const auto isPausedAgain = [&]
        {
            return workFor(engine, script)["state"].asString() == "paused";
        };

        REQUIRE(r.until(engine, isPausedAgain));
        ::updraft::test::Wait::wait(300);
        UPDRAFT_COMPARE(workFor(engine, script)["state"].asString(),
                        std::string("paused")); // the limit is not reached yet
        hoursAhead = 2;
        UPDRAFT_TRY_COMPARE(workFor(engine, script)["state"].asString(), std::string("running"), 5000);
        UPDRAFT_TRY_COMPARE(r.result(script)["code"].asString(), std::string("started"), 10000);

        const auto isInHistory = [&]
        {
            for (const ::updraft::base::Json& h : engine.history(50))
            {
                if (::updraft::base::Text::contains(h["message"].asString(), "reached its time limit"))
                {
                    return true;
                }
            }

            return false;
        };

        REQUIRE(r.until(engine, isInHistory));

        r.job(Op::Stop, script);

        const auto isScriptGone = [&]
        {
            return workFor(engine, script).isNull();
        };

        REQUIRE(r.until(engine, isScriptGone));
        UPDRAFT_TRY(r.result(script)["final"].asBool(), 10000);
        UPDRAFT_COMPARE(r.result(script)["outcome"].asString(), std::string("failed"));
        UPDRAFT_COMPARE(r.result(script)["code"].asString(), std::string("cancelled"));

        const std::string late = r.job(Op::Stop, script); // nothing of that id is running any more

        const auto isLateRefused = [&]
        {
            return r.result(late)["outcome"].asString() == "refused";
        };

        REQUIRE(r.until(engine, isLateRefused));
        UPDRAFT_COMPARE(r.result(late)["code"].asString(), std::string("no-job"));
    }

    // The same for a fetch: paused, the transfer stops; resumed, it goes on (a Range request) and the file is still
    // checked; a second fetch, stopped, ends cancelled.
    void approvedJobCommandsPauseResumeAndStopAFetch()
    {
        CommandRig rig;

        REQUIRE(rig.init());

        ::updraft::test::TempDir served, downloads;
        const std::string image = std::string(400 * 1024, 'x') + "end of image";

        REQUIRE(::updraft::base::Fs::writeFileAtomic(served.filePath("os.iso"), image));

        ::updraft::test::StaticHost host(served.path());

        REQUIRE(host.start());
        host.stallAfter = 128 * 1024; // the first answer sends part of the file, then stalls
        rig.cfg.downloads.enabled = true;
        rig.cfg.downloads.dir = downloads.path();
        rig.cfg.downloads.hosts = { "127.0.0.1" };

        TestEngine engine(rig.cfg);

        REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(engine));

        using Op = updraft::fleet::JobControl::Op;

        const auto fetchOf = [&](const std::string& name)
        {
            auto approved = CommandRig::approvedFor(0, rig.me, updraft::fleet::CommandAction::Fetch);

            approved.fetch =
            {
                name, host.baseUrl().toString() + "os.iso", ::updraft::base::Crypto::sha256Hex(image),
                std::int64_t(image.size())
            };

            return approved;
        };

        const std::string fetch = rig.send(fetchOf("os.iso"));
        const std::string part = downloads.filePath("os.iso.part");

        const auto done = [&]
        {
            return workFor(engine, fetch)["state"].asString() == "running" && !host.requests().empty();
        };

        REQUIRE(rig.until(engine, done));
        ::updraft::test::Wait::wait(500); // the first 128 KiB arrive, then the link goes quiet

        const std::string pauseId = rig.job(Op::Pause, fetch);

        const auto isFetchPaused = [&]
        {
            return workFor(engine, fetch)["state"].asString() == "paused";
        };

        REQUIRE(rig.until(engine, isFetchPaused));
        UPDRAFT_TRY_COMPARE(rig.result(fetch)["code"].asString(), std::string("paused"), 10000);
        host.stallAfter = 0;
        ::updraft::test::Wait::wait(300);
        REQUIRE(!::updraft::test::File::exists(downloads.filePath("os.iso"))); // paused: nothing finished

        const std::int64_t fetched = ::updraft::test::FileInfo(part).size(); // the part kept

        REQUIRE(fetched > 0);
        rig.job(Op::Resume, fetch);

        const auto isFetchGone = [&]
        {
            return workFor(engine, fetch).isNull();
        };

        REQUIRE(rig.until(engine, isFetchGone));
        UPDRAFT_TRY(rig.result(fetch)["final"].asBool(), 10000);
        UPDRAFT_COMPARE(rig.result(fetch)["outcome"].asString(), std::string("applied"));
        UPDRAFT_COMPARE(::updraft::base::Fs::readFile(downloads.filePath("os.iso"), 1 << 20).value_or(""), image);

        const auto gets = host.requests();

        REQUIRE(gets.size() >= 2);
        REQUIRE_MESSAGE(gets.back().headers.contains("range"), "resumed with a Range request");
        UPDRAFT_COMPARE(gets.back().headers.at("range"),
                        "bytes=" + std::to_string(fetched) + "-"); // from where it stopped

        host.stallAfter = 64 * 1024;

        const std::string second = rig.send(fetchOf("again.iso"));

        const auto isSecondRunning = [&]
        {
            return workFor(engine, second)["state"].asString() == "running";
        };

        REQUIRE(rig.until(engine, isSecondRunning));
        rig.job(Op::Stop, second);

        const auto isSecondGone = [&]
        {
            return workFor(engine, second).isNull();
        };

        REQUIRE(rig.until(engine, isSecondGone));
        host.stallAfter = 0;
        UPDRAFT_TRY(rig.result(second)["final"].asBool(), 10000);
        UPDRAFT_COMPARE(rig.result(second)["outcome"].asString(), std::string("failed"));
        UPDRAFT_COMPARE(rig.result(second)["code"].asString(), std::string("cancelled"));
        REQUIRE(!::updraft::test::File::exists(downloads.filePath("again.iso")));
    }

    // An agent that ends while a script, a fetch and an install are under way waits for none of them, and the next one
    // finds the machine in order.
    void anAgentThatEndsStopsAllThatRuns()
    {
#ifdef _WIN32
        const std::string interpreter = "powershell";
        const std::string body = "Start-Sleep -Seconds 120\n";
#else
        const std::string interpreter = "sh";
        const std::string body = "sleep 120\n";
#endif
        CommandRig rig;

        REQUIRE(rig.init());

        std::string why;

        rig.f.sectionExtra = "  Sleep 400\n  Sleep 400\n  Sleep 400\n  Sleep 400\n  Sleep 400\n  Sleep 400\n";
        rig.f.publish("2.0.0", rig.f.makePackage("2.0.0", { { "app.txt", "two" } }, &why));

        ::updraft::test::TempDir served, downloads;
        const std::string image(400 * 1024, 'x');

        REQUIRE(::updraft::base::Fs::writeFileAtomic(served.filePath("os.iso"), image));

        ::updraft::test::StaticHost host(served.path());

        REQUIRE(host.start());
        host.stallAfter = 128 * 1024;
        rig.cfg.downloads.enabled = true;
        rig.cfg.downloads.dir = downloads.path();
        rig.cfg.downloads.hosts = { "127.0.0.1" };
        rig.cfg.scripts.enabled = true;
        rig.cfg.scripts.interpreters = { interpreter };

        auto engine = std::make_unique<TestEngine>(rig.cfg);

        REQUIRE_MESSAGE(engine->start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(*engine));

        auto run = CommandRig::approvedFor(0, rig.me, updraft::fleet::CommandAction::RunScript);

        run.script.interpreter = interpreter;
        run.script.body = body;
        run.script.timeoutSec = 600;

        auto get = CommandRig::approvedFor(0, rig.me, updraft::fleet::CommandAction::Fetch);

        get.fetch =
        {
            "os.iso", host.baseUrl().toString() + "os.iso", ::updraft::base::Crypto::sha256Hex(image),
            std::int64_t(image.size())
        };

        const std::string script = rig.send(run);
        const std::string fetch = rig.send(get);

        const auto bothRun = [&]
        {
            return workFor(*engine, script)["state"].asString() == "running" &&
                   workFor(*engine, fetch)["state"].asString() == "running" && !host.requests().empty();
        };

        REQUIRE(rig.until(*engine, bothRun));
        REQUIRE(engine->install("acme-app", "2.0.0", &engineErr));

        const auto installs = [&]
        {
            for (const ::updraft::base::Json& one : engine->work().list())
            {
                if (one["phase"].asString() == "install")
                {
                    return true;
                }
            }

            return false;
        };

        REQUIRE(::updraft::test::Wait::waitFor(installs, 10000));

        const auto start = std::chrono::steady_clock::now();

        engine.reset();
        REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::seconds(15));

        host.stallAfter = 0;
        engine = std::make_unique<TestEngine>(rig.cfg);
        REQUIRE_MESSAGE(engine->start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(*engine));
        UPDRAFT_COMPARE(rig.f.installed(engine->db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(rig.f.instDir() + "/bin/app.txt"), std::string("one"));
        REQUIRE(engine->work().list().size() == 0);
    }

    // An install the fleet asked for, waiting behind one that runs: paused, its result says so (not final) and it
    // is passed over; resumed, it says queued again; stopped, it is removed and ends cancelled.
    void aQueuedInstallReportsPausedAndQueuedAgain()
    {
        CommandRig rig;

        REQUIRE(rig.init());

        std::string why;

        rig.f.sectionExtra =
            "  Sleep 400\n  Sleep 400\n  Sleep 400\n  Sleep 400\n  Sleep 400\n  Sleep 400\n  Sleep 400\n  Sleep 400\n";
        rig.f.publish("2.0.0", rig.f.makePackage("2.0.0", { { "app.txt", "two" } }, &why));
        rig.f.sectionExtra.clear();
        rig.f.publish("3.0.0", rig.f.makePackage("3.0.0", { { "app.txt", "three" } }, &why));
        rig.cfg.report.installLogs = true;

        TestEngine engine(rig.cfg);

        REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(engine));
        REQUIRE(engine.install("acme-app", "2.0.0", &engineErr)); // takes a few seconds

        using Op = updraft::fleet::JobControl::Op;

        const std::string install = rig.send(installCommand(0, "3.0.0", rig.me));

        const auto done = [&]
        {
            return workFor(engine, install)["state"].asString() == "queued";
        };

        REQUIRE(rig.until(engine, done));
        rig.job(Op::Pause, install);

        const auto isInstallPaused = [&]
        {
            return workFor(engine, install)["state"].asString() == "paused";
        };

        REQUIRE(rig.until(engine, isInstallPaused));
        UPDRAFT_TRY_COMPARE(rig.result(install)["code"].asString(), std::string("paused"), 10000);
        REQUIRE(!rig.result(install)["final"].asBool());
        rig.job(Op::Resume, install);

        const auto isInstallQueued = [&]
        {
            return workFor(engine, install)["state"].asString() == "queued";
        };

        REQUIRE(rig.until(engine, isInstallQueued));
        UPDRAFT_TRY_COMPARE(rig.result(install)["code"].asString(), std::string("queued"), 10000);
        rig.job(Op::Stop, install);

        const auto isInstallGone = [&]
        {
            return workFor(engine, install).isNull();
        };

        REQUIRE(rig.until(engine, isInstallGone));
        UPDRAFT_TRY(rig.result(install)["final"].asBool(), 10000);
        UPDRAFT_COMPARE(rig.result(install)["code"].asString(), std::string("cancelled"));
        UPDRAFT_TRY(!engine.busy(), 30000);
        UPDRAFT_COMPARE(readAll(rig.f.instDir() + "/bin/app.txt"), std::string("two")); // 3.0.0 never ran
    }

    // What a signed command wanted, and that it was refused, is written down whatever log.level says.
    void aRefusedCommandIsAlwaysWrittenDown()
    {
        CommandRig rig;

        REQUIRE(rig.init());
        rig.cfg.log.level = AgentConfig{}.log.level;

        TestEngine engine(rig.cfg);
        std::string err;

        REQUIRE_MESSAGE(engine.start(&err), err);
        REQUIRE(runUntilIdle(engine));

        auto run = CommandRig::approvedFor(0, rig.me, updraft::fleet::CommandAction::RunScript);
        run.script.interpreter = "sh";
        run.script.body = "true\n";
        const std::string script = rig.send(run);
        auto approved = CommandRig::approvedFor(0, rig.me, updraft::fleet::CommandAction::Install);
        approved.product = "never-heard";
        approved.version = "1.0.0";
        const std::string in = rig.send(approved);

        const auto done = [&]
        {
            return rig.result(script)["outcome"].asString() == "refused" &&
                   rig.result(in)["outcome"].asString() == "refused";
        };

        REQUIRE(rig.until(engine, done));

        const std::string all = engine.history(100).dump();

        REQUIRE_MESSAGE((::updraft::base::Text::contains(all, script + " (run-script) approved by Pat: refused") &&
                         ::updraft::base::Text::contains(all, in)),
                        all);
    }

    // A last serial the agent cannot read is not "no commands yet": a validly signed command must still not run, or an
    // old one could replay.
    // A signed install names a package this machine has not heard of yet: it looks first, then decides. Removing it
    // again is a command, too.
    void aSignedInstallRightAfterPublishing()
    {
        CommandRig rig;

        REQUIRE(rig.init());
        rig.cfg.products.clear();

        TestEngine engine(rig.cfg);
        std::string err;

        REQUIRE_MESSAGE(engine.start(&err), err);
        REQUIRE(runUntilIdle(engine));

        const auto change = [](auto& p)
        {
            p.approval = true;
        };

        rig.f.offer("acme-app", Fixture::release(),
                    change); // signed by somebody who may: that is the approval

        auto approved = CommandRig::approvedFor(0, rig.me, updraft::fleet::CommandAction::Install);
        approved.product = "acme-app";
        approved.version = "1.0.0";
        const std::string in = rig.send(approved);

        REQUIRE(!in.empty());

        const auto done = [&]
        {
            return rig.f.installed(engine.db()) == "1.0.0" && !engine.busy();
        };

        REQUIRE(rig.until(engine, done));
        REQUIRE(engine.chosen().find("acme-app"));
        CHECK(engine.chosen().find("acme-app")->by == Chosen::By::Fleet);

        const auto isInstalled = [&]
        {
            return rig.result(in)["outcome"].asString() == "applied";
        };

        REQUIRE(rig.until(engine, isInstalled));

        approved.product = "never-heard";

        const std::string unknown = rig.send(approved);

        const auto isUnknownRefused = [&]
        {
            return rig.result(unknown)["outcome"].asString() == "refused";
        };

        REQUIRE(rig.until(engine, isUnknownRefused));
        CHECK_EQ(rig.result(unknown)["code"].asString(), "no-product");

        approved.action = updraft::fleet::CommandAction::Uninstall;
        approved.product = "acme-app";
        approved.version.clear();

        const std::string out = rig.send(approved);

        REQUIRE(!out.empty());

        const auto isRemoved = [&]
        {
            return !engine.db().product("acme-app") && !engine.busy();
        };

        REQUIRE(rig.until(engine, isRemoved));
        CHECK(!::updraft::test::FileInfo::exists(rig.f.instDir()));

        const auto hasRemovalResult = [&]
        {
            return !rig.result(out).isNull();
        };

        REQUIRE(rig.until(engine, hasRemovalResult));

        const std::string again = rig.send(approved);

        const auto isAgainRefused = [&]
        {
            return rig.result(again)["outcome"].asString() == "refused";
        };

        REQUIRE(rig.until(engine, isAgainRefused));
        CHECK_EQ(rig.result(again)["code"].asString(), "not-installed");
    }

    void anUnreadableSerialRefusesCommands()
    {
        FleetServer server(CommandRig::serverOptions());
        std::string err;
        std::string why;

        REQUIRE(FleetServerTest::start(server, &err));

        Fixture fixture;

        REQUIRE(fixture.init());
        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.publish("2.0.0", fixture.makePackage("2.0.0", { { "app.txt", "two" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        AgentConfig cfg = fixture.config();
        cfg.report.url =
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/v1/report"), std::to_string(server.port()));

        ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
        cfg.report.state = false;
        cfg.report.commands = true;

        const ::updraft::test::Url base(
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(server.port())));
        TestEngine engine(cfg);

        REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(engine));
        REQUIRE(engine.db().setSetting("command.serials", "12x"));
        UPDRAFT_COMPARE(Http::request("POST", base.resolved(::updraft::test::Url("/admin/commands")),
                                      ::updraft::test::TestAdmin::kToken,
                                      fixture.sign(installCommand(10, "2.0.0", CommandRig::machineHashOf(cfg))))
                            .status,
                        200);
        engine.checkNow();
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_TRY(
            [&]
            {
                for (const ::updraft::base::Json& h : engine.history(50))
                {
                    if (::updraft::base::Text::contains(h["message"].asString(), "command serial"))
                    {
                        return true;
                    }
                }

                return false;
            }(),
            15000);
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(engine.db().setting("command.serials"), std::string("12x"));
    }

    void commandsAreIgnoredWhenTheAgentDidNotOptIn()
    {
        FleetServer server(CommandRig::serverOptions());
        std::string err;
        std::string why;

        REQUIRE(FleetServerTest::start(server, &err));

        Fixture fixture;

        REQUIRE(fixture.init());
        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.publish("2.0.0", fixture.makePackage("2.0.0", { { "app.txt", "two" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        AgentConfig cfg = fixture.config();
        cfg.report.url =
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/v1/report"), std::to_string(server.port()));

        ::updraft::test::TestMachines::letIn(server, cfg.stateDir);

        const ::updraft::test::Url base(
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(server.port())));

        UPDRAFT_COMPARE(Http::request("POST", base.resolved(::updraft::test::Url("/admin/commands")),
                                      ::updraft::test::TestAdmin::kToken,
                                      fixture.sign(installCommand(1, "2.0.0", CommandRig::machineHashOf(cfg))))
                            .status,
                        200);

        TestEngine engine(cfg); // report.commands is off

        REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
    }

    void nothingIsQueuedWhenReportingIsOff()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        std::string err;
        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why);

        fixture.publish("1.0.0", v1);
        fixture.setPolicy(1, "1.0.0");

        TestEngine engine(fixture.config());

        REQUIRE_MESSAGE(engine.start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(engine.db().pendingReportCount(), 0);
        REQUIRE(!engine.status().contains("reportsQueued"));
    }

    // updraftctl: each packages operation, from push and from a staged rollout, and only one at a time.
    void packagesFromTheCommandLine()
    {
        Fixture fixture;

        REQUIRE(fixture.init());
        REQUIRE(writeFile(fixture.root + "/pub.key", ::updraft::base::Crypto::toBase64(fixture.keys.secretKey)));

        FleetServer server(CommandRig::serverOptions());
        std::string err;

        REQUIRE(FleetServerTest::start(server, &err));

        const std::string base = "http://127.0.0.1:" + std::to_string(server.port());

        const auto run = [&](std::vector<std::string> a, const std::vector<std::string>& more)
        {
            a.insert(a.end(), more.begin(), more.end());
            return ctl(a, &fixture);
        };

        const std::vector<std::string> push
        {
            "fleet", "push", "--server", base, "--key", fixture.root + "/pub.key", "--all", "--action", "packages"
        };

        const std::vector<std::string> create
        {
            "fleet", "rollout", "create", "--server", base, "--dir", fixture.root + "/plans"
        };

        const std::vector<std::pair<std::vector<std::string>, std::string>> ways =
        {
            {
                { "--install", "htop=3.3.0-4", "--install", "tmux" },
                "install htop"
            },
            {
                { "--remove", "htop" },
                "remove htop"
            },
            {
                { "--update", "openssl" },
                "upgrade openssl"
            },
            {
                { "--upgrade" },
                "upgrade"
            },
            {
                { "--system-update" },
                "system-update"
            },
            {
                { "--refresh" },
                "refresh"
            },
            {
                { "--force-update", "KB5127648" },
                "system-update KB5127648"
            },
            {
                { "--hold-update", "KB5127648", "--until", "2099-01-31" },
                "hold-updates KB5127648"
            },
            {
                { "--hold-updates", "--until", "2099-01-31" },
                "hold-updates"
            },
            {
                { "--release-update", "KB5127648" },
                "release-updates KB5127648"
            },
            {
                { "--release-updates" },
                "release-updates"
            }
        };

        for (const auto& [options, subject] : ways)
        {
            auto result = run(push, options);

            REQUIRE_MESSAGE(result.first == 0, result.second.c_str());

            const auto queued =
                Http::request("GET", ::updraft::test::Url(base + "/admin/commands"), ::updraft::test::TestAdmin::kToken)
                    .body["commands"];
            bool found = false;

            for (const auto& c : queued.array())
            {
                found |= c["subject"].asString().starts_with(subject);
            }

            REQUIRE_MESSAGE(found, subject);
            result = run(create, options);
            REQUIRE_MESSAGE(result.first == 0, result.second.c_str());
        }

        for (const auto& bad :
             std::vector<std::vector<std::string>>
             {
                 {},
                 { "--upgrade", "--system-update" },
                 { "--install", "a", "--remove", "b" },
                 { "--update", "htop=1" },
                 { "--install", "-rf" },
                 { "--hold-updates" },
                 { "--hold-update", "htop", "--until", "2099-01-31" },
                 { "--upgrade", "--until", "2099-01-31" }
             })
        {
            REQUIRE(run(push, bad).first == 2);
            REQUIRE(run(create, bad).first != 0);
        }
    }

    // updraftctl: going back to a snapshot asks first, on every way in, and a snapshot before a push holds the push
    // back until it is taken.
    void snapshotsFromTheCommandLine()
    {
        Fixture fixture;

        REQUIRE(fixture.init());
        REQUIRE(writeFile(fixture.root + "/pub.key", ::updraft::base::Crypto::toBase64(fixture.keys.secretKey)));

        FleetServer server(CommandRig::serverOptions());
        std::string err;

        REQUIRE(FleetServerTest::start(server, &err));

        const std::string base = "http://127.0.0.1:" + std::to_string(server.port());
        const std::string host(32, 'a');

        const auto queued = [&]
        {
            return Http::request("GET", ::updraft::test::Url(base + "/admin/commands"),
                                 ::updraft::test::TestAdmin::kToken)
                .body["commands"];
        };

        const auto push = [&](std::vector<std::string> more)
        {
            std::vector<std::string> list{ "fleet", "push", "--server", base, "--key", fixture.root + "/pub.key" };

            list.insert(list.end(), more.begin(), more.end());
            return list;
        };

        const auto has = [](const std::pair<int, std::string>& r, const std::string& part)
        {
            REQUIRE_MESSAGE(::updraft::base::Text::contains(r.second, part), r.second.c_str());
        };

        const std::vector<std::string> revert
        {
            "--machine", host, "--action", "vm", "--op", "revert", "--vm", "lab01", "--snapshot", "before-2"
        };

        const auto with = [](std::vector<std::string> a, const std::vector<std::string>& b)
        {
            a.insert(a.end(), b.begin(), b.end());
            return a;
        };

        auto result = ctl(push(revert), &fixture); // no terminal to ask at: a no

        UPDRAFT_COMPARE(result.first, 2);
        has(result, "Everything that happened in lab01 since the snapshot before-2 was taken is lost for good");
        has(result, "not confirmed: nothing was approved or sent");
        UPDRAFT_COMPARE(ctl(push(with(revert, { "--confirm", "before-3" })), &fixture).first, 2);
        UPDRAFT_COMPARE(ctl(push(with(revert, { "--dry-run" })), &fixture).first,
                        2); // a printed command can be sent too

        const std::string file = fixture.root + "/revert.json";

        writeFile(file, R"({"vms":[{"op":"revert","name":"lab01","snapshot":"before-2"}]})");
        UPDRAFT_COMPARE(ctl(push({ "--machine", host, "--action", "vm", "--vms", file }), &fixture).first, 2);
        has(ctl(push({ "--machine", host, "--action", "vm", "--op", "snapshot", "--vm", "lab01" }), &fixture),
            "--snapshot NAME goes with");
        has(ctl(push({ "--machine", host, "--action", "vm", "--op", "snapshot", "--vm", "lab01", "--snapshot", "A b" }),
                &fixture),
            ".snapshot must be");
        has(ctl(push(
        {
            "--all", "--action", "install", "--product", "app", "--version", "2.0.0", "--snapshot-first", "s1",
            "--snapshot-vm", "lab01"
        }),
                &fixture),
            "--vm-host ID");
        has(ctl(push(
                    { "--machine", host, "--action", "check-now", "--snapshot-first", "s1", "--snapshot-vm", "lab01" }),
                &fixture),
            "changes something");
        has(ctl(push(
        {
            "--machine", host, "--action", "install", "--product", "app", "--version", "x", "--snapshot-first", "s1",
            "--snapshot-vm", "lab01"
        }),
                &fixture),
            "Enter a version");
        UPDRAFT_COMPARE(queued().size(), std::size_t(0));
        result = ctl(push(with(revert, { "--confirm", "before-2" })), &fixture);
        REQUIRE_MESSAGE(result.first == 0, result.second.c_str());
        UPDRAFT_COMPARE(queued()[std::size_t(0)]["subject"].asString(), std::string("revert lab01 to before-2"));

        const auto until = ::updraft::base::Time::parseIso(queued()[std::size_t(0)]["expires"].asString());

        REQUIRE((until && *until < ::updraft::base::Time::now() + std::chrono::minutes(61))); // not a day later

        const std::vector<std::string> copy
        {
            "--machine", host, "--action", "vm", "--op", "copy", "--vm", "lab01", "--hypervisor", "fusion", "--network",
            "lab", "--dry-run"
        };

        result = ctl(push(with(copy, { "--as", "lab02", "--as", "lab03" })), &fixture);
        REQUIRE_MESSAGE(result.first == 0, result.second.c_str());

        const auto printed = ::updraft::base::Json::parse(result.second.substr(result.second.find('{')));

        REQUIRE_MESSAGE(printed, result.second);

        const std::string command =
            ::updraft::base::Crypto::fromBase64Up((*printed)["payload"].asString(), 1 << 16).value_or("");
        for (const char* part : { R"("copy_of":"lab01")", R"("name":"lab02")", R"("name":"lab03")", "00:50:56:" })
        {
            REQUIRE_MESSAGE(::updraft::base::Text::contains(command, part), command);
        }

        has(ctl(push(copy), &fixture), "--op copy needs");
        has(ctl(push(with(copy, { "--as", "lab01" })), &fixture), "is the new VM itself");

        const auto adopt = ctl(
            push({ "--action", "vm", "--op", "adopt", "--vm", "Windows XP", "--hypervisor", "proxmox", "--dry-run" }),
            &fixture);

        has(adopt, "--op adopt needs"); // what it is called here

        // the agents' side: each new command answered once, as `answers` says for its action
        std::map<std::string, std::string> answers;
        std::vector<std::string> order;
        std::set<std::string> seen{ queued()[std::size_t(0)]["id"].asString() };

        const auto agent = [&]
        {
            const auto list = queued();
            for (const ::updraft::base::Json& c : list.array())
            {
                const std::string id = c["id"].asString();
                const std::string action = c["action"].asString();

                if (!answers.contains(action) || !seen.insert(id).second)
                {
                    continue;
                }

                order.push_back(action);

                const std::string target = c["targets"]["machines"][std::size_t(0)].asString();

                Http::request("POST", ::updraft::test::Url(base + "/v1/report"), {},
                              R"({"reports":[{"type":"command_result","machine":")" + target + R"(","command":")" + id +
                                  R"(",)" + answers[action] + "}]}");
            }
        };

        const std::string guest(32, 'b');

        const std::vector<std::string> install
        {
            "--machine", guest, "--action", "install", "--product", "app", "--version", "2.0.0", "--snapshot-first",
            "s1", "--snapshot-vm", "lab01", "--vm-host", host
        };

        answers =
        {
            {
                "vm",
                R"("outcome":"refused","code":"snapshots-unsupported","final":true)"
            },
            {
                "install",
                R"("outcome":"applied","code":"","final":true)"
            }
        };

        result = ctlWith(push(install), fixture, agent);
        UPDRAFT_COMPARE(result.first, 1);
        has(result, "the push was not sent");
        has(result, "snapshots work on VMware Fusion, libvirt and Proxmox VE only");
        UPDRAFT_COMPARE(order, (std::vector<std::string>{ "vm" }));
        order.clear();

        answers =
        {
            {
                "vm",
                R"("outcome":"applied","code":"","final":true)"
            },
            {
                "install",
                R"("outcome":"failed","code":"health","final":true)"
            }
        };

        result = ctlWith(push(install), fixture, agent);
        UPDRAFT_COMPARE(result.first, 1);
        UPDRAFT_COMPARE(order, (std::vector<std::string>{ "vm", "install" }));
        has(result, "the push did not succeed. Next step, to go back to the snapshot:");
        has(result, " --machine '" + host + "' --action vm --op revert --vm lab01 --snapshot s1");
        REQUIRE(!::updraft::base::Text::contains(result.second, "--token")); // the token is not printed

        // accepted, and a result nobody has: neither is called a failure
        answers["install"] = R"("outcome":"applied","code":"","final":true)";
        result = ctlWith(push(install), fixture, agent);
        UPDRAFT_COMPARE(result.first, 0);
        has(result, "if it turns out badly, go back");

        std::vector<std::string> everyone = install;

        everyone.erase(everyone.begin(), everyone.begin() + 2);
        everyone.push_back("--all");
        result = ctlWith(push(everyone), fixture, agent);
        UPDRAFT_COMPARE(result.first, 0);
        has(result, "the result of the push is not known yet: look at it first");
        agent(); // that one is not waited for, so it may still be open here
        answers["install"] = R"("outcome":"applied","code":"","final":false)";

        const auto held = [&]
        {
            // the agent held it: its log ends without saying success or failure
            agent();

            const auto list = queued();

            if (order.size() < 8 || list[std::size_t(0)]["action"].asString() != "install")
            {
                return;
            }

            Http::request(
                "POST", ::updraft::test::Url(base + "/v1/report"), {},
                R"({"reports":[{"type":"install_log","machine":")" + guest + R"(","log":")" +
                    list[std::size_t(0)]["id"].asString() +
                    R"(","product":"app","version":"2.0.0","kind":"install","state":"held","bytes":0,"truncated":false}]})");
        };

        UPDRAFT_COMPARE(order.size(), std::size_t(6));
        result = ctlWith(push(install), fixture, held);
        UPDRAFT_COMPARE(result.first, 1);
        has(result, "is not known: updraftctl fleet output --command");
        REQUIRE_MESSAGE(!::updraft::base::Text::contains(result.second, "did not succeed"), result.second.c_str());

        const auto now = queued();

        UPDRAFT_COMPARE(now.size(), std::size_t(10)); // and nothing went back by itself
        UPDRAFT_COMPARE(now[std::size_t(1)]["subject"].asString(), std::string("snapshot lab01 as s1"));
        REQUIRE(now[std::size_t(0)]["serial"].asInt() > now[std::size_t(1)]["serial"].asInt());
    }

    void fleetStatusAndRolloutWarning()
    {
        FleetServer server(CommandRig::serverOptions());
        std::string err;

        REQUIRE(FleetServerTest::start(server, &err));

        const std::string base =
            ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(server.port()));

        for (int i = 0; i < 10; ++i)
        {
            const bool fails = i < 2;
            const std::string one = ::updraft::test::TextOps::args(
                std::string(
                    R"({"machine":"%1","product":"acme-app","from":"1.0.0","version":"2.0.0","channel":"stable","kind":"update","outcome":"%2","error_code":"%3","rollback":false})"),
                {
                    ::updraft::test::TextOps::formatNumber(0x10000000 + i, 0, 16), fails ? "failed" : "succeeded",
                    fails ? "download" : ""
                });

            UPDRAFT_COMPARE(
                Http::request("POST", ::updraft::test::Url(base + "/v1/report"), {}, "{\"reports\":[" + one + "]}")
                    .body["accepted"]
                    .asInt(),
                std::int64_t(1));
        }

        auto result = ctl({ "fleet", "status", "--server", base });

        REQUIRE_MESSAGE(result.first == 0, (result.second).c_str());
        REQUIRE_MESSAGE(::updraft::base::Text::contains(result.second, "acme-app: 10 machine(s)"),
                        (result.second).c_str());
        REQUIRE_MESSAGE((::updraft::base::Text::contains(result.second, "2.0.0 ×8") &&
                         ::updraft::base::Text::contains(result.second, "1.0.0 ×2")),
                        (result.second).c_str());
        REQUIRE_MESSAGE(
            (::updraft::base::Text::contains(result.second, "newest 2.0.0: 10 attempt(s), 2 failed (20%)") &&
             ::updraft::base::Text::contains(result.second, "consider pausing")),
            (result.second).c_str());
        REQUIRE_MESSAGE(::updraft::base::Text::contains(result.second, "2.0.0 download ×2"), (result.second).c_str());
        ::updraft::test::CtlSession::use("nope");
        result = ctl({ "fleet", "status", "--server", base });
        REQUIRE((result.first != 0 && ::updraft::base::Text::contains(result.second, "you are not signed in")));
        ::updraft::test::CtlSession::use(::updraft::test::TestAdmin::kToken);

        // policy rollout checks the fleet first and warns (it still writes the policy: the publisher decides)
        Fixture fixture;

        REQUIRE(fixture.init());
        REQUIRE(writeFile(fixture.root + "/pub.key", ::updraft::base::Crypto::toBase64(fixture.keys.secretKey)));

        const std::string policy = fixture.root + "/channels.json";

        result = ctl(
        {
            "policy", "promote", "acme-app", "2.0.0", "--file", policy, "--rollout", "10", "--key",
            fixture.root + "/pub.key"
        },
                     &fixture);
        REQUIRE_MESSAGE(result.first == 0, (result.second).c_str());
        result = ctl(
        {
            "policy", "rollout", "acme-app", "50", "--file", policy, "--key", fixture.root + "/pub.key",
            "--fleet-server", base
        },
                     &fixture);
        REQUIRE_MESSAGE(result.first == 0, (result.second).c_str());
        REQUIRE_MESSAGE((::updraft::base::Text::contains(result.second, "warning: acme-app newest 2.0.0") &&
                         ::updraft::base::Text::contains(result.second, "20%")),
                        (result.second).c_str());
        REQUIRE((::updraft::base::Text::contains(readAll(policy), "\"rollout_pct\": 50") ||
                 ::updraft::base::Text::contains(readAll(policy), "\"rollout_pct\":50")));
    }
};

UPDRAFT_CASE(TstFleet, installGateOrder)
UPDRAFT_CASE(TstFleet, approvedJobCommandsPauseResumeAndStopAScript)
UPDRAFT_CASE(TstFleet, approvedJobCommandsPauseResumeAndStopAFetch)
UPDRAFT_CASE(TstFleet, aQueuedInstallReportsPausedAndQueuedAgain)
UPDRAFT_CASE(TstFleet, anAgentThatEndsStopsAllThatRuns)
UPDRAFT_CASE(TstFleet, commandQueueRowsKeepTheirFormat)
UPDRAFT_CASE(TstFleet, machineStoreRowsKeepTheirFormat)
UPDRAFT_CASE(TstFleet, reportStoreRowsKeepTheirFormat)
UPDRAFT_CASE(TstFleet, policyTargetFloor)
UPDRAFT_CASE(TstFleet, holdRuleMerges)
UPDRAFT_CASE(TstFleet, serverChecksTokensAndInput)
UPDRAFT_CASE(TstFleet, summaryCountsVersionsFailuresAndQuietMachines)
UPDRAFT_CASE(TstFleet, agentReportsEveryJob)
UPDRAFT_CASE(TstFleet, machineStateReachesTheFleetView)
UPDRAFT_CASE(TstFleet, theServerRefusesMalformedSnapshots)
UPDRAFT_CASE(TstFleet, softwareReports)
UPDRAFT_CASE(TstFleet, reportsWaitWhileTheServerIsDown)
UPDRAFT_CASE(TstFleet, consoleApiStoresTelemetryAndEvaluatesRules)
UPDRAFT_CASE(TstFleet, agentSendsTelemetryOnlyWhenOptedIn)
UPDRAFT_CASE(TstFleet, agentSendsPostureOnlyWhenOptedIn)
UPDRAFT_CASE(TstFleet, agentSendsDisksOnlyWhenOptedIn)
UPDRAFT_CASE(TstFleet, agentTellsAndChangesAccountsOnlyWhenAllowed)
UPDRAFT_CASE(TstFleet, desktopCommandsHoldAPlaceOnlyOnceQueued)
UPDRAFT_CASE(TstFleet, approvedCommandsReachTheAgentAndOnlyValidOnesRun)
UPDRAFT_CASE(TstFleet, aSignedInstallRightAfterPublishing)
UPDRAFT_CASE(TstFleet, anUnreadableSerialRefusesCommands)
UPDRAFT_CASE(TstFleet, commandsAreIgnoredWhenTheAgentDidNotOptIn)
UPDRAFT_CASE(TstFleet, aRefusedCommandIsAlwaysWrittenDown)
UPDRAFT_CASE(TstFleet, nothingIsQueuedWhenReportingIsOff)
UPDRAFT_CASE(TstFleet, packagesFromTheCommandLine)
UPDRAFT_CASE(TstFleet, snapshotsFromTheCommandLine)
UPDRAFT_CASE(TstFleet, fleetStatusAndRolloutWarning)
