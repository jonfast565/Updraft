// Fleet reports: agents report each job to updraft-fleet-server (queued while it is unreachable), admins read the
// summary with updraftctl fleet status, and policy promote/rollout warn when the newest version fails too often.
#include "AgentFixture.h"
#include "updraft/base/Time.h"
#include "CommandQueue.h"
#include "FleetSummary.h"
#include "MachineStore.h"
#include "ReportStore.h"

#include "FleetServer.h"
#include "../support/FleetServerTest.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/agent/ReportFacts.h"
#include "updraft/agent/HoldRule.h"
#include "updraft/agent/InstallGate.h"
#include "updraft/agent/PolicyTarget.h"

#include "../support/Fetch.h"
#include "ChildProcess.h"
#include "Dates.h"
#include "Files.h"
#include "JsonOps.h"
#include "TextOps.h"
#include "Urls.h"
#include "Utility.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using namespace agenttest;
static std::string engineErr;   // what the engine said last (its calls take std strings)

namespace {

const std::string kGoodReport = R"({"machine":"0123456789abcdef0123456789abcdef","platform":"macos-arm64","agent":"0.1.0","product":"acme-app","from":"","version":"1.0.0","channel":"stable","kind":"install","automatic":true,"outcome":"succeeded","rollback":false,"ts":"2026-12-17T10:00:00Z"})";
const std::string kBadMachine = R"({"machine":"/Users/someone","product":"acme-app","version":"1.0.0","outcome":"succeeded"})";
const std::string kBadOutcome = R"({"machine":"0123456789abcdef","product":"acme-app","version":"1.0.0","outcome":"exploded"})";

// Whether `body` names `path` in any spelling: as given, with forward or back slashes, or JSON-escaped. An empty
// path names nothing.
bool mentions(const std::string &body, std::string path)
{
    if (path.empty()) return false;
    std::string fwd = path, back = path;
    std::replace(fwd.begin(), fwd.end(), '\\', '/');
    std::replace(back.begin(), back.end(), '/', '\\');
    const std::string escaped = ::updraft::base::Text::replaceAll(back, "\\", "\\\\");
    for (const std::string &f : {path, fwd, back, escaped})
        if (::updraft::base::Text::contains(body, f)) return true;
    return false;
}

struct Http {
    int status = 0;
    ::updraft::base::Json body;
};

Http request(const std::string &method, const ::updraft::test::Url &url, const std::string &token, const std::string &body = {})
{
    const auto a = updraft::test::Fetch::run(method == "POST" ? "POST" : "GET", url.toString(), token, body);
    return {a.status, ::updraft::test::JsonOps::parse(a.body)};
}

FleetServer::Options serverOptions(std::uint16_t port = 0)
{
    FleetServer::Options o;
    o.http.port = port;
    o.http.maxRequest = 256 * 1024;
    o.reportToken = "agents";
    o.adminToken = "admin";
    o.keepBodies = true;
    return o;
}

::updraft::base::Json productSummary(const ::updraft::base::Json &s, const std::string &name = "acme-app")
{
    for (const ::updraft::base::Json &v : s["products"])
        if (v["product"].asString() == name) return v;
    return ::updraft::test::JsonOps::object();
}

// runs updraftctl while this process keeps serving (the server lives in-process)
std::pair<int, std::string> ctl(const std::vector<std::string> &args)
{
    ::updraft::test::Process p;
    p.start(UPDRAFTCTL_EXE, args);
    if (!p.waitForStarted(5000)) return {-1, {}};
    ::updraft::test::DeadlineTimer limit(60000);
    while (p.state() != ::updraft::test::Process::NotRunning && !limit.hasExpired()) ::updraft::test::Wait::wait(20);
    return {p.exitCode(), std::string(p.readAllStandardOutput() + p.readAllStandardError())};
}

// A command for the fixture's one machine (its hashed id, as the agent computes it)
std::string machineHashOf(const AgentConfig &cfg)
{
    return std::string(::updraft::base::Crypto::toHex(::updraft::base::Crypto::sha256(cfg.publicKey + '|' + cfg.machineId)).substr(0, 32));
}

updraft::fleet::Command installCommand(std::int64_t serial, const std::string &version, const std::string &machine, const std::string &id = {})
{
    updraft::fleet::Command c;
    c.id = (id.empty() ? ::updraft::base::Text::qtArg(std::string("cmd-%1"), std::to_string(serial)) : id);
    c.serial = serial;
    c.issued = updraft::base::Time::now() - std::chrono::seconds(30);
    c.expires = c.issued + std::chrono::hours(1);
    c.action = updraft::fleet::CommandAction::Install;
    c.product = "acme-app";
    c.version = version;
    c.overrideWindow = true;
    c.machines = {machine};
    return c;
}

std::string signQ(const updraft::fleet::Command &c, const std::string &key)
{
    return std::string(updraft::fleet::CommandSigner::sign(c, std::string_view(key)));
}



} // namespace

class TstFleet {
public:
    // The std helpers give what the Qt code they replaced gave.
    void installGateOrder()
    {
        using updraft::agent::InstallGate;
        using namespace std::chrono;
        const updraft::base::TimePoint now = updraft::base::TimePoint(hours(500000));
        updraft::MaintenanceWindow closed;
        closed.enabled = true;
        closed.startMinute = 120;
        closed.endMinute = 180;
        InstallGate::Inputs in;
        in.now = now;
        UPDRAFT_COMPARE(InstallGate::decide(in).reason, std::string("approval"));              // ask mode, not approved
        in.automatic = true;
        UPDRAFT_COMPARE(InstallGate::decide(in).reason, std::string());                          // auto, no window
        in.publisherNext = now + hours(5);
        UPDRAFT_COMPARE(InstallGate::decide(in).reason, std::string("scheduled"));              // the publisher's date first
        REQUIRE(InstallGate::decide(in).until == now + hours(5));
        in.publisherNext.reset();
        in.automatic = false;
        in.since = now - hours(30);
        in.forceAfterHours = 24;
        UPDRAFT_COMPARE(InstallGate::decide(in).reason, std::string());                          // forced: the clock ran out
        in.floor = now - hours(10);
        UPDRAFT_COMPARE(InstallGate::decide(in).reason, std::string("approval"));              // ...counted from the floor
        REQUIRE(InstallGate::decide(in).until == now + hours(14));
        in.approved = true;
        in.chosen = now + hours(2);
        UPDRAFT_COMPARE(InstallGate::decide(in).reason, std::string("scheduled"));              // the user's time
        in.chosen = now - hours(1);
        UPDRAFT_COMPARE(InstallGate::decide(in).reason, std::string());
        in.chosen.reset();
        in.window = &closed;
        const auto w = InstallGate::decide(in);   // the window is in local time: check against its own answer
        UPDRAFT_COMPARE(w.reason, closed.contains(now) ? std::string() : std::string("window"));
        if (!w.reason.empty()) REQUIRE(w.until == closed.nextStart(now));
    }
    // No publisher schedule means "now", exactly: a later reading of the clock must not look like a publisher date.
    // Servers in the field hold command rows the Qt relay wrote: the std queue must write the same bytes.
    void commandQueueRowsKeepTheirFormat()
    {
        std::string err;
        const auto db = updraft::db::Database::open("sqlite://:memory:", &err);
        REQUIRE_MESSAGE(db, err.c_str());
        CommandQueue q(*db);
        REQUIRE(q.createTables(&err));
        const auto keys = ::updraft::base::Crypto::generateKeyPair();
        auto c = installCommand(7, "2.0.0", "00112233aabbccdd");
        c.hostGroups = {"lab"};
        const auto now = updraft::base::Time::parseIso("2026-03-29T01:30:00.250Z").value();
        c.issued = now;
        c.expires = now + std::chrono::hours(1);
        std::string id;
        UPDRAFT_COMPARE(q.enqueue(signQ(c, keys.secretKey), now, &id), std::string());
        const auto row = db->queryRow("SELECT received, expires, targets FROM commands");
        UPDRAFT_COMPARE(row->text(0), std::string("2026-03-29T01:30:00Z"));
        UPDRAFT_COMPARE(row->text(1), std::string("2026-03-29T02:30:00Z"));
        UPDRAFT_COMPARE(row->text(2), std::string(R"({"all":false,"host_groups":["lab"],"machines":["00112233aabbccdd"]})"));
        UPDRAFT_COMPARE(q.deliverable("00112233aabbccdd", {}, 0, now).size(), std::size_t(1));
        UPDRAFT_COMPARE(q.deliverable("00112233aabbccdd", {}, 0, c.expires).size(), std::size_t(0));
        UPDRAFT_COMPARE(q.deliverable("ffffffffffffffff", {"lab"}, 0, now).size(), std::size_t(1));
    }

    // The std machine store writes the telemetry row the Qt one did (facts sorted, compact) and keeps its limits.
    void machineStoreRowsKeepTheirFormat()
    {
        std::string err;
        const auto db = updraft::db::Database::open("sqlite://:memory:", &err);
        REQUIRE_MESSAGE(db, err.c_str());
        REQUIRE(db->execute("CREATE TABLE machine_state (machine TEXT, product TEXT, received TEXT, platform TEXT, agent TEXT, host_groups TEXT, "
                            "installed TEXT, channel TEXT, install_mode TEXT, ready TEXT, ready_reason TEXT, install_at TEXT, delivery TEXT)"));
        MachineStore m(*db);
        REQUIRE(m.createTables(&err));
        const ::updraft::base::Json facts = ::updraft::test::JsonOps::object({{"z.n", 86400}, {"disk.free_gb", 41.5}, {"os.version", "macOS 27.2"}, {"ok", true}});
        const ::updraft::base::Json entry = ::updraft::test::JsonOps::object({{"type", "telemetry"}, {"machine", "00112233aabbccdd"}, {"platform", std::string(45, 'p')}, {"agent", "1.2.0"},
                                {"host_groups", ::updraft::test::JsonOps::array({"lab", "eu"})}, {"label", "Desk"}, {"facts", facts}});
        REQUIRE(m.storeTelemetry(entry, "2026-03-29T01:30:00Z"));
        const auto row = db->queryRow("SELECT platform, host_groups, facts FROM machine_telemetry");
        UPDRAFT_COMPARE(row->text(0), std::string(40, 'p'));
        UPDRAFT_COMPARE(row->text(1), std::string("lab,eu"));
        UPDRAFT_COMPARE(row->text(2), ::updraft::base::Json(facts).dump());
        UPDRAFT_COMPARE(db->scalar("SELECT COUNT(*) FROM telemetry_history").value(), updraft::db::Value(std::int64_t(2)));   // the numbers only

        ::updraft::base::Json bad = entry;
        bad.set("facts", ::updraft::test::JsonOps::object({{"bad key", 1}}));
        REQUIRE(!m.storeTelemetry(bad, "2026-03-29T01:30:00Z"));
        bad.set("facts", ::updraft::test::JsonOps::object());
        bad.set("label", "two\nlines");
        REQUIRE(!m.storeTelemetry(bad, "2026-03-29T01:30:00Z"));
        const auto one = m.machine("00112233aabbccdd", updraft::base::Time::parseIso("2026-03-29T01:31:00Z").value());
        UPDRAFT_COMPARE(one["label"].asString(), std::string("Desk"));
        UPDRAFT_COMPARE(one["facts"]["agent.version"].asString(), std::string("1.2.0"));
        REQUIRE(m.machine("ffffffffffffffff", updraft::base::Time::now()).isNull());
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
        const ::updraft::base::Json entries = ::updraft::test::JsonOps::array({
            ::updraft::test::JsonOps::object({{"machine", "00112233aabbccdd"}, {"product", "acme-app"}, {"version", "2.0.0"}, {"from", "1.0.0"}, {"outcome", "failed"},
                        {"error_code", "verify"}, {"automatic", true}, {"channel", std::string(41, 'c')}}),
            ::updraft::test::JsonOps::object({{"machine", "00112233aabbccdd"}, {"product", "acme-app"}, {"version", "not a version"}, {"outcome", "failed"}}),
            ::updraft::test::JsonOps::object({{"type", "state"}, {"machine", "00112233aabbccdd"}, {"host_groups", ::updraft::test::JsonOps::array({"lab"})},
                        {"products", ::updraft::test::JsonOps::array({::updraft::test::JsonOps::object({{"product", "acme-app"}, {"installed", "1.0.0"}, {"ready", "2.0.0"},
                                                            {"ready_reason", "scheduled"}, {"install_at", "2026-03-29T03:00:00"}})})}}),
            ::updraft::test::JsonOps::object({{"type", "state"}, {"machine", "00112233aabbccdd"},
                        {"products", ::updraft::test::JsonOps::array({::updraft::test::JsonOps::object({{"product", "acme-app"}, {"ready", "2.0.0"}, {"ready_reason", "because"}})})}})});
        const auto now = updraft::base::Time::parseIso("2026-03-29T01:30:00.250Z").value();
        UPDRAFT_COMPARE(reports.store(entries, now), 2);
        const auto r = db->queryRow("SELECT received, channel, automatic, rollback, error_code FROM reports");
        UPDRAFT_COMPARE(r->text(0), std::string("2026-03-29T01:30:00Z"));
        UPDRAFT_COMPARE(r->text(1), std::string(40, 'c'));
        UPDRAFT_COMPARE(r->integer(2), std::int64_t(1));
        UPDRAFT_COMPARE(r->integer(3), std::int64_t(0));
        UPDRAFT_COMPARE(r->text(4), std::string("verify"));
        const auto st = db->queryRow("SELECT host_groups, installed, ready, ready_reason, install_at FROM machine_state");
        UPDRAFT_COMPARE(st->text(0), std::string("lab"));
        UPDRAFT_COMPARE(st->text(3), std::string("scheduled"));
        UPDRAFT_COMPARE(st->text(4), std::string("2026-03-29T03:00:00"));   // a local time without a zone, as Qt accepted it
    }


    void policyTargetFloor()
    {
        using namespace std::chrono;
        const updraft::base::TimePoint now = updraft::base::TimePoint(hours(500000));
        updraft::agent::PolicyTarget t;
        REQUIRE(t.nextAllowed(now) == now);
        updraft::agent::InstallGate::Inputs in;
        in.now = now;
        in.automatic = true;
        in.publisherNext = t.nextAllowed(now);
        UPDRAFT_COMPARE(updraft::agent::InstallGate::decide(in).reason, std::string());
        updraft::InstallSchedule s;
        s.notBefore = now + hours(3);
        t.publisher.push_back(s);
        REQUIRE(t.nextAllowed(now) == now + hours(3));
        REQUIRE(t.nextAllowed(now + hours(4)) == now + hours(4));
    }
    void holdRuleMerges()
    {
        using updraft::agent::HoldRule;
        struct Case { const char *oldV, *oldR, *newV, *newR; bool keepOld, keepSince, keepApproval; };
        const Case cases[] = {
            {"", "", "2.0.0", "approval", false, false, false},           // nothing waiting
            {"", "", "2.0.0", "rollout", false, false, false},
            {"2.0.0", "approval", "2.0.0", "window", false, true, true},  // same release, new reason
            {"2.0.0", "approval", "3.0.0", "approval", false, false, false},
            {"2.0.0", "approval", "3.0.0", "next", true, false, false},   // fetched ahead never replaces a real update
            {"2.0.0", "rollout", "3.0.0", "next", false, false, false},
            {"2.0.0", "next", "2.0.0", "approval", false, false, true},   // became this machine's update: clock restarts
            {"2.0.0", "next", "2.0.0", "rollout", false, true, true},
        };
        for (const Case &c : cases) {
            const auto m = HoldRule::merge(c.oldV, c.oldR, c.newV, c.newR);
            const std::string what = std::string(c.oldV) + '/' + c.oldR + " -> " + c.newV + '/' + c.newR;
            REQUIRE_MESSAGE((m.keepOld == c.keepOld && m.keepSince == c.keepSince && m.keepApproval == c.keepApproval), what.c_str());
        }
    }
    void serverChecksTokensAndInput()
    {
        FleetServer s(serverOptions());
        std::string err;
        REQUIRE_MESSAGE(FleetServerTest::start(s, &err), (err).c_str());
        const ::updraft::test::Url base(::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(s.port())));
        const std::string batch = "{\"reports\":[" + kGoodReport + "," + kBadMachine + "," + kBadOutcome + "]}";
        UPDRAFT_COMPARE(request("POST", base.resolved(::updraft::test::Url("/v1/report")), {}, batch).status, 401);
        UPDRAFT_COMPARE(request("POST", base.resolved(::updraft::test::Url("/v1/report")), "wrong", batch).status, 401);
        UPDRAFT_COMPARE(request("POST", base.resolved(::updraft::test::Url("/v1/report")), "agents", "not json").status, 400);
        std::string many = "{\"reports\":[";
        for (int i = 0; i < 101; ++i) many += (i ? "," : "") + kGoodReport;
        UPDRAFT_COMPARE(request("POST", base.resolved(::updraft::test::Url("/v1/report")), "agents", many + "]}").status, 413);
        const Http ok = request("POST", base.resolved(::updraft::test::Url("/v1/report")), "agents", batch);
        UPDRAFT_COMPARE(ok.status, 200);
        UPDRAFT_COMPARE(int(ok.body["accepted"].asInt()), 1);   // the malformed ones are skipped
        UPDRAFT_COMPARE(request("GET", base.resolved(::updraft::test::Url("/admin/fleet")), "agents").status, 401);   // the report token is not an admin token
        const Http sum = request("GET", base.resolved(::updraft::test::Url("/admin/fleet?product=acme-app")), "admin");
        UPDRAFT_COMPARE(sum.status, 200);
        UPDRAFT_COMPARE(int(productSummary(sum.body)["machines"].asInt()), 1);
    }

    void summaryCountsVersionsFailuresAndQuietMachines()
    {
        FleetServer s(serverOptions());
        std::string err;
        REQUIRE(FleetServerTest::start(s, &err));
        const ::updraft::test::Url base(::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(s.port())));
        auto rep = [](const char *machine, const char *from, const char *version, const char *outcome, const char *code = "", const char *kind = "update", const char *channel = "stable") {
            return ::updraft::test::TextOps::args(std::string(R"({"machine":"%1","product":"acme-app","from":"%2","version":"%3","outcome":"%4","error_code":"%5","kind":"%6","channel":"%7","rollback":%8})"), {machine, from, version, outcome, code, kind, channel, std::string(std::string_view(kind) == "rollback" ? "true" : "false")});
        };
        const std::vector<std::string> reports = {
            rep("aaaaaaaa", "", "1.0.0", "succeeded", "", "install"), rep("bbbbbbbb", "", "1.0.0", "succeeded", "", "install"),
            rep("cccccccc", "", "1.0.0", "succeeded", "", "install", "beta"),
            rep("aaaaaaaa", "1.0.0", "2.0.0", "succeeded"), rep("bbbbbbbb", "1.0.0", "2.0.0", "failed", "health"),
            rep("bbbbbbbb", "2.0.0", "1.0.0", "succeeded", "", "rollback"), rep("cccccccc", "1.0.0", "2.0.0", "succeeded", "", "update", "beta"),
        };
        REQUIRE(int(request("POST", base.resolved(::updraft::test::Url("/v1/report")), "agents", "{\"reports\":[" + ::updraft::base::Text::join(reports, std::string(1, ',')) + "]}").body["accepted"].asInt()) == 7);
        const ::updraft::base::Json p = productSummary(request("GET", base.resolved(::updraft::test::Url("/admin/fleet?stale_days=7")), "admin").body);
        UPDRAFT_COMPARE(int(p["machines"].asInt()), 3);
        UPDRAFT_COMPARE(p["versions"], (::updraft::test::JsonOps::array({::updraft::test::JsonOps::object({{"version", "1.0.0"}, {"machines", 1}}), ::updraft::test::JsonOps::object({{"version", "2.0.0"}, {"machines", 2}})})));
        UPDRAFT_COMPARE(p["failures"], (::updraft::test::JsonOps::array({::updraft::test::JsonOps::object({{"version", "2.0.0"}, {"error_code", "health"}, {"count", 1}})})));
        UPDRAFT_COMPARE(int(p["rollbacks"].asInt()), 1);
        UPDRAFT_COMPARE(p["newest"]["version"].asString(), std::string("2.0.0"));
        UPDRAFT_COMPARE(int(p["newest"]["attempts"].asInt()), 3);
        UPDRAFT_COMPARE(int(p["newest"]["failed"].asInt()), 1);
        REQUIRE((p["stale"].size() == 0));
        // channel filter, and "not seen for 0 days" lists every machine
        const ::updraft::base::Json beta = productSummary(request("GET", base.resolved(::updraft::test::Url("/admin/fleet?channel=beta&stale_days=-1")), "admin").body);
        UPDRAFT_COMPARE(int(beta["machines"].asInt()), 1);
        UPDRAFT_COMPARE(beta["stale"].size(), 1);
    }

    // install, then an update whose health check fails (rolled back automatically): three reports, none of which
    // carries a path, a user name, a host name or an error message
    void agentReportsEveryJob()
    {
        Fixture f;
        REQUIRE(f.init());
        FleetServer s(serverOptions());
        std::string why, err;
        REQUIRE(FleetServerTest::start(s, &err));
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        const auto v2 = f.makePackage("2.0.0", {{"app.txt", "two"}}, &why);
        f.publish("1.0.0", v1);
        f.publish("2.0.0", v2);
        AgentConfig cfg = f.config({CMAKE_COMMAND_PATH, "-E", "true"});
        cfg.report.url = ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/v1/report"), std::to_string(s.port()));
        cfg.report.token = "agents";
        cfg.report.state = false;   // these tests are about job reports
        {
            TestEngine a(cfg);
            REQUIRE_MESSAGE(a.start(&engineErr), engineErr.c_str());
            f.setPolicy(1, "1.0.0");
            REQUIRE(runUntilIdle(a));
            UPDRAFT_TRY_COMPARE(FleetServerTest::count(s), 1, 10000);
            UPDRAFT_COMPARE(int(a.status()["reportsQueued"].asInt()), 0);
        }
        cfg.products[0].healthCheck = {CMAKE_COMMAND_PATH, "-E", "false"};
        TestEngine b(cfg);
        REQUIRE_MESSAGE(b.start(&engineErr), engineErr.c_str());
        f.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(b));
        UPDRAFT_TRY(!b.busy(), 30000);
        UPDRAFT_COMPARE(f.installed(b.db()), std::string("1.0.0"));
        UPDRAFT_TRY(b.db().pendingReportCount() == 0 && FleetServerTest::count(s) > 0, 10000);

        const ::updraft::base::Json p = productSummary(request("GET", ::updraft::test::Url(::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/admin/fleet"), std::to_string(s.port()))), "admin").body);
        UPDRAFT_COMPARE(int(p["machines"].asInt()), 1);
        UPDRAFT_COMPARE(p["versions"], (::updraft::test::JsonOps::array({::updraft::test::JsonOps::object({{"version", "1.0.0"}, {"machines", 1}})})));
        UPDRAFT_COMPARE(p["failures"], (::updraft::test::JsonOps::array({::updraft::test::JsonOps::object({{"version", "2.0.0"}, {"error_code", "health"}, {"count", 1}})})));
        UPDRAFT_COMPARE(int(p["rollbacks"].asInt()), 1);

        const std::string all = FleetServerTest::bodies(s);
        REQUIRE_MESSAGE((!mentions(all, f.root) && !mentions(all, ::updraft::test::Dir::homePath())), all.c_str());
        REQUIRE_MESSAGE((!::updraft::base::Text::contains(all, ::updraft::test::Env::get("USER")) || ::updraft::test::Env::get("USER").empty()), all.c_str());
        REQUIRE_MESSAGE(!::updraft::base::Text::contains(all, "machine-1"), "the machine id itself is never sent, only a hash");
        REQUIRE_MESSAGE(!::updraft::base::Text::contains(all, "health check failed"), "error messages stay on the machine; only the error code is sent");
    }

    // A snapshot of the machine travels beside the job reports, so the fleet view can say "412 machines have 2.0.0
    // downloaded, installing Saturday 02:00" before anything has installed.
    void machineStateReachesTheFleetView()
    {
        FleetServer s(serverOptions());
        std::string err, why;
        REQUIRE(FleetServerTest::start(s, &err));
        Fixture f;
        REQUIRE(f.init());
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", {{"app.txt", "two"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.report.url = ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/v1/report"), std::to_string(s.port()));
        cfg.report.token = "agents";
        cfg.hostGroups = {"lab"};
        TestEngine e(cfg);
        REQUIRE_MESSAGE(e.start(&engineErr), engineErr.c_str());
        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));
        e.setClock([&] { return ::updraft::test::DateTime::toStd(now); });
        REQUIRE(runUntilIdle(e));
        // 2.0.0 is published for Saturday 03:00
        f.channelExtra = R"(,"install_at":"2026-12-19T03:00")";
        f.policyFormat = 2;
        f.setPolicy(2, "2.0.0", "1.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_TRY(e.db().pendingReportCount() == 0, 10000);

        const ::updraft::base::Json p = productSummary(request("GET", ::updraft::test::Url(::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/admin/fleet"), std::to_string(s.port()))), "admin").body);
        UPDRAFT_COMPARE(int(p["machines"].asInt()), 1);
        UPDRAFT_COMPARE(p["versions"], (::updraft::test::JsonOps::array({::updraft::test::JsonOps::object({{"version", "1.0.0"}, {"machines", 1}})})));
        UPDRAFT_COMPARE(p["ready"], (::updraft::test::JsonOps::array({::updraft::test::JsonOps::object({{"version", "2.0.0"}, {"reason", "scheduled"}, {"machines", 1}})})));
        const ::updraft::base::Json sched = p["scheduled"];
        UPDRAFT_COMPARE(sched.size(), 1);
        UPDRAFT_COMPARE(::updraft::test::DateTime::fromString(sched[0]["install_at"].asString(), ::updraft::test::DateTime::ISODate), ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 19), ::updraft::test::Time(3, 0)));

        // nothing changed: asking again sends nothing
        const int bodies = FleetServerTest::count(s);
        REQUIRE(runUntilIdle(e));
        ::updraft::test::Wait::wait(300);
        UPDRAFT_COMPARE(FleetServerTest::count(s), bodies);
        // it installs when its time comes: the snapshot follows and the "ready" row goes away
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 19), ::updraft::test::Time(3, 5));
        e.reevaluate();
        UPDRAFT_TRY(!e.busy() && f.installed(e.db()) == "2.0.0", 30000);
        UPDRAFT_TRY(e.db().pendingReportCount() == 0 && FleetServerTest::count(s) > 0, 10000);
        const ::updraft::test::Url fleetUrl(::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/admin/fleet"), std::to_string(s.port())));
        UPDRAFT_TRY(!productSummary(request("GET", fleetUrl, "admin").body).contains("ready"), 5000);
        const ::updraft::base::Json after = productSummary(request("GET", ::updraft::test::Url(::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/admin/fleet"), std::to_string(s.port()))), "admin").body);
        UPDRAFT_COMPARE(after["versions"], (::updraft::test::JsonOps::array({::updraft::test::JsonOps::object({{"version", "2.0.0"}, {"machines", 1}})})));

        // what the snapshot carries: no paths, names or the machine id itself
        const std::string all = FleetServerTest::bodies(s);
        REQUIRE((::updraft::base::Text::contains(all, "\"type\":\"state\"") && ::updraft::base::Text::contains(all, "\"host_groups\":[\"lab\"]")));
        REQUIRE_MESSAGE((!mentions(all, f.root) && !mentions(all, ::updraft::test::Dir::homePath()) && !::updraft::base::Text::contains(all, "machine-1")), all.c_str());

        // the CLI prints it
        const auto r = ctl({"fleet", "status", "--server", ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(s.port())), "--token", "admin"});
        REQUIRE_MESSAGE(r.first == 0, (r.second).c_str());
    }

    void theServerRejectsMalformedSnapshots()
    {
        FleetServer s(serverOptions());
        std::string err;
        REQUIRE(FleetServerTest::start(s, &err));
        const ::updraft::test::Url url(::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/v1/report"), std::to_string(s.port())));
        auto post = [&](const std::string &state) { return int(request("POST", url, "agents", "{\"reports\":[" + state + "]}").body["accepted"].asInt()); };
        const std::string good = R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","installed":"1.0.0","ready":"2.0.0","ready_reason":"scheduled","install_at":"2026-12-19T03:00:00Z"}]})";
        UPDRAFT_COMPARE(post(good), 1);
        UPDRAFT_COMPARE(post(R"({"type":"state","machine":"zz","products":[{"product":"a"}]})"), 0);                                                          // bad machine
        UPDRAFT_COMPARE(post(R"({"type":"state","machine":"0123456789abcdef","products":[]})"), 0);                                                            // empty
        UPDRAFT_COMPARE(post(R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","ready":"2.0.0","ready_reason":"whenever"}]})"), 0);  // bad reason
        UPDRAFT_COMPARE(post(R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","ready":"x","ready_reason":"window"}]})"), 0);         // bad version
        UPDRAFT_COMPARE(post(R"({"type":"state","machine":"0123456789abcdef","host_groups":["has space"],"products":[{"product":"a"}]})"), 0);                // bad group
        UPDRAFT_COMPARE(post(R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","ready":"2.0.0","ready_reason":"window","install_at":"later"}]})"), 0);
        UPDRAFT_COMPARE(post(R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","installed":"1.0.0","delivery":"vendor","ready":"2.0.0","ready_reason":"attended"}]})"), 1);
        UPDRAFT_COMPARE(post(R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","delivery":"smuggled"}]})"), 0);
    }

    // Offline: reports wait in the state database, oldest first, at most 100; nothing is queued when reporting is off.
    void reportsWaitWhileTheServerIsDown()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why, err;
        std::uint16_t port = 0;
        {
            FleetServer probe(serverOptions());
            REQUIRE(FleetServerTest::start(probe, &err));
            port = probe.port();
        }   // closed again: nothing listens on `port` now
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.report.url = ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/v1/report"), std::to_string(port));
        cfg.report.token = "agents";
        cfg.report.state = false;   // these tests are about job reports
        TestEngine e(cfg);
        REQUIRE_MESSAGE(e.start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(e));   // install
        REQUIRE_MESSAGE(e.install("acme-app", "1.0.0", &engineErr), engineErr.c_str());   // repair: a second report
        UPDRAFT_TRY(!e.busy(), 30000);
        UPDRAFT_TRY_COMPARE(e.db().pendingReportCount(), 2, 5000);
        ::updraft::test::Wait::wait(200);
        UPDRAFT_COMPARE(int(e.status()["reportsQueued"].asInt()), 2);

        FleetServer s(serverOptions(port));
        REQUIRE_MESSAGE(FleetServerTest::start(s, &err), (err).c_str());
        REQUIRE(runUntilIdle(e));   // the next check sends what waited
        UPDRAFT_TRY_COMPARE(e.db().pendingReportCount(), 0, 10000);
        UPDRAFT_COMPARE(FleetServerTest::count(s), 1);
        const ::updraft::base::Json sent = ::updraft::test::JsonOps::parse(s.receivedBodies().front())["reports"];
        UPDRAFT_COMPARE(sent.size(), 2);
        REQUIRE(sent[0]["automatic"].asBool());    // oldest first: the policy's install ...
        REQUIRE(!sent[1]["automatic"].asBool());   // ... then the manual one

        // the cap
        for (int i = 0; i < 105; ++i) REQUIRE(e.db().queueReport("{\"n\":" + std::to_string(i) + "}", 100));
        UPDRAFT_COMPARE(e.db().pendingReportCount(), 100);
        UPDRAFT_COMPARE(e.db().pendingReports(1).at(0).second, std::string("{\"n\":5}"));   // the five oldest were dropped
    }

    // The console API: telemetry in, machines / detail / history / rules / compliance out; bad input changes nothing.
    void consoleApiStoresTelemetryAndEvaluatesRules()
    {
        FleetServer s(serverOptions());
        std::string err;
        REQUIRE(FleetServerTest::start(s, &err));
        const ::updraft::test::Url base(::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(s.port())));
        auto get = [&](const std::string &path, const std::string &token = "admin") { return request("GET", base.resolved(::updraft::test::Url(path)), token); };
        auto send = [&](const std::string &method, const std::string &path, const std::string &body) {
            // as Qt's client sent it: no content type given, so a form's
            const auto a = updraft::test::Fetch::run(method == "PUT" ? "PUT" : "POST", base.resolved(::updraft::test::Url(path)).toString(), "admin",
                                                     body, "application/x-www-form-urlencoded");
            return Http{a.status, ::updraft::test::JsonOps::parse(a.body)};
        };
        auto report = [&](const std::string &entry) { return int(request("POST", base.resolved(::updraft::test::Url("/v1/report")), "agents", "{\"reports\":[" + entry + "]}").body["accepted"].asInt()); };

        UPDRAFT_COMPARE(get("/admin/machines", "wrong").status, 401);
        UPDRAFT_COMPARE(get("/admin/rules", "").status, 401);
        UPDRAFT_COMPARE(get("/admin/machines/zz").status, 404);

        const std::string rules = R"({"rules":[
            {"id":"disk","title":"At least 10 GB free","fact":"disk.free_gb","op":"ge","value":10},
            {"id":"agent","title":"Agent 1.0 or newer","fact":"agent.version","op":"version_ge","value":"1.0.0"}]})";
        UPDRAFT_COMPARE(send("PUT", "/admin/rules", rules).status, 200);
        UPDRAFT_COMPARE(get("/admin/rules").body["rules"].size(), 2);
        // a bad rule set is refused whole: the old rules stay
        UPDRAFT_COMPARE(send("PUT", "/admin/rules", R"({"rules":[{"id":"x","title":"t","fact":"f","op":"nope"}]})").status, 400);
        UPDRAFT_COMPARE(send("PUT", "/admin/rules", R"({"rules":[{"id":"d","title":"t","fact":"f","op":"present"},{"id":"d","title":"t","fact":"f","op":"present"}]})").status, 400);
        UPDRAFT_COMPARE(get("/admin/rules").body["rules"].size(), 2);

        const std::string good = R"({"type":"telemetry","machine":"0123456789abcdef0123456789abcdef","platform":"macos-arm64","agent":"0.1.0","host_groups":["lab"],"label":"Build Mac","hostname":"build-1","check_interval_minutes":60,"facts":{"disk.free_gb":4.5,"agent.uptime_s":120,"os.version":"macOS 27"}})";
        UPDRAFT_COMPARE(report(good), 1);
        UPDRAFT_COMPARE(report(R"({"type":"telemetry","machine":"0123456789abcdef0123456789abcdef","facts":{"nested":{"a":1}}})"), 0);   // not a scalar
        UPDRAFT_COMPARE(report(R"({"type":"telemetry","machine":"zz","facts":{}})"), 0);
        UPDRAFT_COMPARE(report(R"({"type":"telemetry","machine":"0123456789abcdef0123456789abcdef","facts":{"bad key":1}})"), 0);
        UPDRAFT_COMPARE(report(R"({"type":"telemetry","machine":"0123456789abcdef0123456789abcdef","label":"a\nb","facts":{}})"), 0);

        const ::updraft::base::Json machines = get("/admin/machines").body["machines"];
        UPDRAFT_COMPARE(machines.size(), 1);
        const ::updraft::base::Json m = machines[0];
        UPDRAFT_COMPARE(m["label"].asString(), std::string("Build Mac"));
        UPDRAFT_COMPARE(m["presence"].asString(), std::string("Online"));
        UPDRAFT_COMPARE(int(m["compliance"]["pass"].asInt()), 0);    // agent 0.1.0 is not >= 1.0.0, and disk 4.5 < 10
        UPDRAFT_COMPARE(int(m["compliance"]["fail"].asInt()), 2);

        const ::updraft::base::Json detail = get("/admin/machines/0123456789abcdef0123456789abcdef").body;
        UPDRAFT_COMPARE(detail["facts"]["disk.free_gb"].asNumber(), 4.5);
        REQUIRE(::updraft::base::Text::contains(detail["findings"][0]["evidence"].asString(), "disk.free_gb"));
        const ::updraft::base::Json points = get("/admin/machines/0123456789abcdef0123456789abcdef?history=disk.free_gb").body["points"];
        UPDRAFT_COMPARE(points.size(), 1);

        // load facts keep a history like any other number, and the job list and script text need the admin token
        for (const char *cpu : {"12.5", "40"})
            UPDRAFT_COMPARE(report(std::string(R"({"type":"telemetry","machine":"0123456789abcdef0123456789abcdef","agent":"0.1.0","facts":{"disk.free_gb":4.5,"cpu.percent":)") + cpu +
                                   R"(,"memory.used_gb":6.25,"memory.total_gb":16,"disk.used_gb":120.5,"disk.total_gb":250}})"), 1);
        const ::updraft::base::Json cpuPoints = get("/admin/machines/0123456789abcdef0123456789abcdef?history=cpu.percent").body["points"];
        UPDRAFT_COMPARE(cpuPoints.size(), 2);
        UPDRAFT_COMPARE(cpuPoints[1]["value"].asNumber(), 40.0);
        UPDRAFT_COMPARE(get("/admin/machines/0123456789abcdef0123456789abcdef").body["facts"]["memory.total_gb"].asNumber(), 16.0);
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
        FleetServer s(serverOptions());
        std::string err, why;
        REQUIRE(FleetServerTest::start(s, &err));
        Fixture f;
        REQUIRE(f.init());
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.report.url = ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/v1/report"), std::to_string(s.port()));
        cfg.report.token = "agents";
        cfg.report.label = "Front desk";
        {   // off by default: no telemetry entry
            TestEngine e(cfg);
            REQUIRE_MESSAGE(e.start(&engineErr), engineErr.c_str());
            REQUIRE(runUntilIdle(e));
            UPDRAFT_TRY(e.db().pendingReportCount() == 0 && FleetServerTest::count(s) > 0, 10000);
            REQUIRE(!::updraft::base::Text::contains(FleetServerTest::bodies(s), "telemetry"));
        }
        s.clearReceivedBodies();
        cfg.report.telemetry = true;
        {   // on, anonymous
            TestEngine e(cfg);
            REQUIRE_MESSAGE(e.start(&engineErr), engineErr.c_str());
            REQUIRE(runUntilIdle(e));
            UPDRAFT_TRY(e.db().pendingReportCount() == 0 && ::updraft::base::Text::contains(FleetServerTest::bodies(s), "telemetry"), 10000);
            const std::string all = FleetServerTest::bodies(s);
            REQUIRE_MESSAGE((::updraft::base::Text::contains(all, "disk.free_gb") && ::updraft::base::Text::contains(all, "agent.version")), all.c_str());
            REQUIRE_MESSAGE((!::updraft::base::Text::contains(all, "Front desk") && !::updraft::base::Text::contains(all, "hostname")), all.c_str());
            for (const char *fact : {"memory.used_gb", "memory.total_gb", "disk.used_gb", "disk.total_gb"})
                REQUIRE_MESSAGE(::updraft::base::Text::contains(all, fact), all.c_str());
        }
        s.clearReceivedBodies();
        cfg.report.identify = true;
        cfg.stateDir = (f.root + "/state2");   // a fresh agent, so the once-per-interval throttle does not hold it back
        ::updraft::test::Dir().mkpath(cfg.stateDir);
        TestEngine e(cfg);
        REQUIRE_MESSAGE(e.start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(e));
        UPDRAFT_TRY(e.db().pendingReportCount() == 0 && ::updraft::base::Text::contains(FleetServerTest::bodies(s), "hostname"), 10000);
        REQUIRE(::updraft::base::Text::contains(FleetServerTest::bodies(s), "Front desk"));
    }

    // server (relay) -> agent: a command signed by the publisher installs; forged, replayed, expired and foreign ones do nothing
    void signedCommandsReachTheAgentAndOnlyValidOnesRun()
    {
        FleetServer s(serverOptions());
        std::string err, why;
        REQUIRE(FleetServerTest::start(s, &err));
        Fixture f;
        REQUIRE(f.init());
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", {{"app.txt", "two"}}, &why));
        f.publish("3.0.0", f.makePackage("3.0.0", {{"app.txt", "three"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.report.url = ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/v1/report"), std::to_string(s.port()));
        cfg.report.token = "agents";
        cfg.report.state = false;
        cfg.report.commands = true;
        const ::updraft::test::Url base(::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(s.port())));
        auto post = [&](const std::string &envelope) { return request("POST", base.resolved(::updraft::test::Url("/admin/commands")), "admin", envelope); };
        const std::string me = machineHashOf(cfg);

        TestEngine e(cfg);
        REQUIRE_MESSAGE(e.start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));

        // the server takes only well-formed envelopes
        UPDRAFT_COMPARE(post("not json").status, 400);
        UPDRAFT_COMPARE(post(R"({"payload":"e30=","signature":"x"})").status, 400);

        // not for this machine, forged (wrong key), expired: the server relays what it can route; the agent refuses all three
        const auto other = ::updraft::base::Crypto::generateKeyPair();
        auto expired = installCommand(3, "3.0.0", me);
        expired.issued = updraft::base::Time::now() - std::chrono::hours(48);
        expired.expires = expired.issued + std::chrono::minutes(1);
        UPDRAFT_COMPARE(post(signQ(installCommand(1, "3.0.0", "0000000000000000"), f.keys.secretKey)).status, 200);
        UPDRAFT_COMPARE(post(signQ(installCommand(2, "3.0.0", me), other.secretKey)).status, 200);
        UPDRAFT_COMPARE(post(signQ(expired, f.keys.secretKey)).status, 400);   // the relay drops an already expired one
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(e.db().settingNumber("command.serial"), std::int64_t(0));   // none of those counted

        // the genuine one installs, and its result reaches the server
        UPDRAFT_COMPARE(post(signQ(installCommand(10, "2.0.0", me), f.keys.secretKey)).status, 200);
        REQUIRE(runUntilIdle(e));
        UPDRAFT_TRY_COMPARE(f.installed(e.db()), std::string("2.0.0"), 30000);
        UPDRAFT_TRY(!e.busy(), 30000);
        UPDRAFT_COMPARE(e.db().settingNumber("command.serial"), std::int64_t(10));
        ::updraft::base::Json cmds = request("GET", base.resolved(::updraft::test::Url("/admin/commands")), "admin").body;
        UPDRAFT_TRY((cmds = request("GET", base.resolved(::updraft::test::Url("/admin/commands")), "admin").body, [&] {
            for (const ::updraft::base::Json &v : cmds["commands"])
                if (v["id"].asString() == "cmd-10") return int(v["applied"].asInt()) == 1;
            return false;
        }()), 10000);

        // replay: the same serial again, and an older one, are ignored even though they are validly signed
        UPDRAFT_COMPARE(post(signQ(installCommand(10, "3.0.0", me, "cmd-replay"), f.keys.secretKey)).status, 400);   // duplicate serial at the relay
        UPDRAFT_COMPARE(post(signQ(installCommand(5, "3.0.0", me), f.keys.secretKey)).status, 200);
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(e.db().settingNumber("command.serial"), std::int64_t(10));   // serial 5 never ran
        for (const ::updraft::base::Json &h : e.history(50)) REQUIRE(h["version"].asString() != "3.0.0");
        // a fast push does not outlive the signed policy: the next check puts the machine back to what the policy says
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
    }

    // A last serial the agent cannot read is not "no commands yet": a validly signed command must still not run, or an
    // old one could replay.
    void anUnreadableSerialRefusesCommands()
    {
        FleetServer s(serverOptions());
        std::string err, why;
        REQUIRE(FleetServerTest::start(s, &err));
        Fixture f;
        REQUIRE(f.init());
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", {{"app.txt", "two"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.report.url = ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/v1/report"), std::to_string(s.port()));
        cfg.report.token = "agents";
        cfg.report.state = false;
        cfg.report.commands = true;
        const ::updraft::test::Url base(::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(s.port())));
        TestEngine e(cfg);
        REQUIRE_MESSAGE(e.start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(e));
        REQUIRE(e.db().setSetting("command.serial", "12x"));
        UPDRAFT_COMPARE(request("POST", base.resolved(::updraft::test::Url("/admin/commands")), "admin", signQ(installCommand(10, "2.0.0", machineHashOf(cfg)), f.keys.secretKey)).status, 200);
        e.checkNow();
        REQUIRE(runUntilIdle(e));
        UPDRAFT_TRY([&] {
            for (const ::updraft::base::Json &h : e.history(50)) if (::updraft::base::Text::contains(h["message"].asString(), "command serial")) return true;
            return false;
        }(), 15000);
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(e.db().setting("command.serial"), std::string("12x"));
    }

    void commandsAreIgnoredWhenTheAgentDidNotOptIn()
    {
        FleetServer s(serverOptions());
        std::string err, why;
        REQUIRE(FleetServerTest::start(s, &err));
        Fixture f;
        REQUIRE(f.init());
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", {{"app.txt", "two"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.report.url = ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1/v1/report"), std::to_string(s.port()));
        cfg.report.token = "agents";
        const ::updraft::test::Url base(::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(s.port())));
        UPDRAFT_COMPARE(request("POST", base.resolved(::updraft::test::Url("/admin/commands")), "admin", signQ(installCommand(1, "2.0.0", machineHashOf(cfg)), f.keys.secretKey)).status, 200);
        TestEngine e(cfg);   // report.commands is off
        REQUIRE_MESSAGE(e.start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
    }

    void nothingIsQueuedWhenReportingIsOff()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why, err;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        REQUIRE_MESSAGE(e.start(&engineErr), engineErr.c_str());
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(e.db().pendingReportCount(), 0);
        REQUIRE(!e.status().contains("reportsQueued"));
    }

    void fleetStatusAndRolloutWarning()
    {
        FleetServer s(serverOptions());
        std::string err;
        REQUIRE(FleetServerTest::start(s, &err));
        const std::string base = ::updraft::base::Text::qtArg(std::string("http://127.0.0.1:%1"), std::to_string(s.port()));
        std::string batch = "{\"reports\":[";
        for (int i = 0; i < 10; ++i) {
            const bool fails = i < 2;
            batch += (i ? "," : "") + ::updraft::test::TextOps::args(std::string(R"({"machine":"%1","product":"acme-app","from":"1.0.0","version":"2.0.0","channel":"stable","kind":"update","outcome":"%2","error_code":"%3","rollback":false})"), {::updraft::test::TextOps::formatNumber(0x10000000 + i, 0, 16), fails ? "failed" : "succeeded", fails ? "download" : ""});
        }
        UPDRAFT_COMPARE(int(request("POST", ::updraft::test::Url(base + "/v1/report"), "agents", batch + "]}").body["accepted"].asInt()), 10);

        auto r = ctl({"fleet", "status", "--server", base, "--token", "admin"});
        REQUIRE_MESSAGE(r.first == 0, (r.second).c_str());
        REQUIRE_MESSAGE(::updraft::base::Text::contains(r.second, "acme-app: 10 machine(s)"), (r.second).c_str());
        REQUIRE_MESSAGE((::updraft::base::Text::contains(r.second, "2.0.0 ×8") && ::updraft::base::Text::contains(r.second, "1.0.0 ×2")), (r.second).c_str());
        REQUIRE_MESSAGE((::updraft::base::Text::contains(r.second, "newest 2.0.0: 10 attempt(s), 2 failed (20%)") && ::updraft::base::Text::contains(r.second, "consider pausing")), (r.second).c_str());
        REQUIRE_MESSAGE(::updraft::base::Text::contains(r.second, "2.0.0 download ×2"), (r.second).c_str());
        r = ctl({"fleet", "status", "--server", base, "--token", "nope"});
        REQUIRE((r.first != 0 && ::updraft::base::Text::contains(r.second, "refused the token")));

        // policy rollout checks the fleet first and warns (it still writes the policy: the publisher decides)
        Fixture f;
        REQUIRE(f.init());
        REQUIRE(writeFile(f.root + "/pub.key", ::updraft::base::Crypto::toBase64(f.keys.secretKey)));
        const std::string policy = f.root + "/channels.json";
        r = ctl({"policy", "promote", "acme-app", "2.0.0", "--file", policy, "--rollout", "10", "--key", f.root + "/pub.key"});
        REQUIRE_MESSAGE(r.first == 0, (r.second).c_str());
        r = ctl({"policy", "rollout", "acme-app", "50", "--file", policy, "--key", f.root + "/pub.key", "--fleet-server", base, "--fleet-token", "admin"});
        REQUIRE_MESSAGE(r.first == 0, (r.second).c_str());
        REQUIRE_MESSAGE((::updraft::base::Text::contains(r.second, "warning: acme-app newest 2.0.0") && ::updraft::base::Text::contains(r.second, "20%")), (r.second).c_str());
        REQUIRE((::updraft::base::Text::contains(readAll(policy), "\"rollout_pct\": 50") || ::updraft::base::Text::contains(readAll(policy), "\"rollout_pct\":50")));
    }
};

UPDRAFT_CASE(TstFleet, installGateOrder)
UPDRAFT_CASE(TstFleet, commandQueueRowsKeepTheirFormat)
UPDRAFT_CASE(TstFleet, machineStoreRowsKeepTheirFormat)
UPDRAFT_CASE(TstFleet, reportStoreRowsKeepTheirFormat)
UPDRAFT_CASE(TstFleet, policyTargetFloor)
UPDRAFT_CASE(TstFleet, holdRuleMerges)
UPDRAFT_CASE(TstFleet, serverChecksTokensAndInput)
UPDRAFT_CASE(TstFleet, summaryCountsVersionsFailuresAndQuietMachines)
UPDRAFT_CASE(TstFleet, agentReportsEveryJob)
UPDRAFT_CASE(TstFleet, machineStateReachesTheFleetView)
UPDRAFT_CASE(TstFleet, theServerRejectsMalformedSnapshots)
UPDRAFT_CASE(TstFleet, reportsWaitWhileTheServerIsDown)
UPDRAFT_CASE(TstFleet, consoleApiStoresTelemetryAndEvaluatesRules)
UPDRAFT_CASE(TstFleet, agentSendsTelemetryOnlyWhenOptedIn)
UPDRAFT_CASE(TstFleet, signedCommandsReachTheAgentAndOnlyValidOnesRun)
UPDRAFT_CASE(TstFleet, anUnreadableSerialRefusesCommands)
UPDRAFT_CASE(TstFleet, commandsAreIgnoredWhenTheAgentDidNotOptIn)
UPDRAFT_CASE(TstFleet, nothingIsQueuedWhenReportingIsOff)
UPDRAFT_CASE(TstFleet, fleetStatusAndRolloutWarning)
