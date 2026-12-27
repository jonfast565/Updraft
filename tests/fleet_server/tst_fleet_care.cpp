// Looking after a fleet: finding machines by a condition, on SQLite and (UPDRAFT_TEST_PG_URL) PostgreSQL, through the
// admin API and with updraftctl.
#include "../support/Answered.h"
#include "TestUtil.h"
#include "StoreFixture.h"
#include "../accounts/AccountsServer.h"
#include "FleetServer.h"
#include "SealedScripts.h"
#include "TestMachines.h"
#include "ComplianceHistory.h"
#include "FleetCare.h"
#include "FleetMetrics.h"
#include "FleetSummary.h"
#include "ForgottenMachines.h"
#include "HousekeepingOptions.h"
#include "WakeStore.h"

#include "Fetch.h"
#include "ChildProcess.h"
#include "Files.h"
#include "updraft/model/DiskReport.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/accounts/EndpointTable.h"
#include "updraft/agent/AgentConfig.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/MachineTags.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/WakePlan.h"
#include "updraft/model/EnrolCode.h"

#include <thread>

using namespace updraft;
using base::Json;
using base::Text;
using test::Store;

namespace
{

Json telemetry(const std::string& machine, const std::string& label, const Json& facts)
{
    return Json()
        .set("type", "telemetry")
        .set("machine", machine)
        .set("platform", "macos-arm64")
        .set("agent", "1.2.0")
        .set("label", label)
        .set("facts", facts);
}

// A running server with an admin token, and updraftctl to talk to it.
struct Api
{
    std::unique_ptr<FleetServer> server;
    std::string base;

    explicit Api(FleetServer::Options o = {})
    {
        o.adminToken = "ADMIN-TOKEN";
        server = std::make_unique<FleetServer>(o);
        std::string err;
        REQUIRE_MESSAGE(server->start(&err), err.c_str());
        updraft::test::TestMachines::of(*server);
        base = "http://127.0.0.1:" + std::to_string(server->port());
    }

    test::Fetch::Answer call(const std::string& method, const std::string& path, const std::string& body = {},
                             const std::string& token = "ADMIN-TOKEN") const
    {
        return test::Fetch::run(method, base + path, token, body);
    }

    Json get(const std::string& path) const { return Json::parse(call("GET", path).body).value_or(Json()); }

    void report(const Json& entry) const
    {
        const auto a = call("POST", "/v1/report", Json().set("reports", Json::Array{ entry }).dump());
        REQUIRE_MESSAGE(a.status == 200, a.body.c_str());
    }

    struct Ran
    {
        int code = -1;
        std::string out, err;
    };

    Ran ctl(std::vector<std::string> args, bool yes = false) const
    {
        args.insert(args.begin(), "fleet");
        args.insert(args.end(), { "--server", base, "--token-file", ::updraft::test::tokenFile("ADMIN-TOKEN") });
        test::Process p;
        const test::Answered::Call c =
            yes ? test::Answered::yes(UPDRAFTCTL_EXE, args) : test::Answered::Call{ UPDRAFTCTL_EXE, args };
        p.start(c.program, c.args);
        REQUIRE(p.waitForFinished(60000));
        return { p.exitCode(), p.readAllStandardOutput(), p.readAllStandardError() };
    }
};

const std::string kThird = "1234123412341234";

Json wakeReport(const std::string& machine, const std::string& network, const std::vector<std::string>& macs, bool send)
{
    Json m = Json::Array{};

    for (const std::string& mac : macs)
    {
        m.push(mac);
    }

    return Json()
        .set("type", "machine_wake")
        .set("machine", machine)
        .set("network", network)
        .set("macs", m)
        .set("send", send);
}

Json disksReport(const std::string& machine, double total, double used)
{
    DiskReport r;
    r.add("/", true, total, used);

    r.disks =
    {
        {
            "sda",
            "Fast disk",
            931,
            DiskReport::Health::Good,
            {}
        }
    };

    return Json().set("type", "disks").set("machine", machine).set("report", r.toJson());
}

// A server whose data file a test can open too, to let a machine's last report grow old.
struct AgeingApi
{
    test::TempDir dir;
    Api api
    {
        [this]
        {
            FleetServer::Options o;
            o.dataFile = dir.filePath("fleet.sqlite");
            return o;
        }()
    };

    void lastSeenDaysAgo(const std::string& machine, int days) const
    {
        std::string err;
        const auto db = db::Database::open("sqlite://" + dir.filePath("fleet.sqlite"), &err);
        REQUIRE_MESSAGE(db, err.c_str());

        for (const char* table : { "machine_telemetry", "machine_state", "reports" })
        {
            REQUIRE(db->execute(std::string("UPDATE ") + table + " SET received = ? WHERE machine = ?",
                                { base::Time::toIso(base::Time::now() - std::chrono::days(days)), machine }));
        }
    }
};

// Somebody who may sign every command, as options for updraftctl.
std::vector<std::string> approvedBySomebody(const std::string& folder, std::vector<std::string> args)
{
    const auto me = test::Operator::everything();
    const auto fleet = test::Operators::fleet({ &me });
    const std::pair<std::string, std::string> files[] =
    {
        {
            "key",
            base::Crypto::toBase64(me.pair.secretKey)
        },
        {
            "root.pem",
            fleet.root.front().pem()
        },
        {
            "trust.json",
            fleet.json()
        },
        {
            "trust.json.sig",
            fleet.sig()
        }
    };

    for (const auto& [name, text] : files)
    {
        REQUIRE(base::Fs::writeFileAtomic(folder + "/" + name, text));
    }

    args.insert(args.end(),
                { "--key", folder + "/key", "--root", folder + "/root.pem", "--trust", folder + "/trust.json" });
    return args;
}

} // namespace

class TstFleetCare
{
public:
    // ---- finding by a condition ------------------------------------------------------------------------------------

    void aConditionListsOnlyMachinesItHoldsFor()
    {
        for (const std::string& url : Store::urls())
        {
            const Store s(url);
            s.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 4)), 0);
            s.report(telemetry(Store::kOther, "Roomy", Json().set("disk.free_gb", 400)), 0);
            s.report(telemetry(kThird, "Silent", Json().set("cpu.percent", 1)), 0);
            const auto c = fleet::RuleLanguage::parseCondition("disk.free < 10 GB");
            const Json r = s.machines->matching(c.expr, s.now);
            UPDRAFT_COMPARE(r["machines"].size(), std::size_t(1));
            UPDRAFT_COMPARE(r["machines"][0]["id"].asString(), Store::kMachine);
            REQUIRE(Text::contains(r["machines"][0]["evidence"].asString(), "disk.free_gb = 4"));
            UPDRAFT_COMPARE(r["undetermined"].asInt(), std::int64_t(1)); // never listed as a match
            // the negation does not list it either: not known is not "no"
            const Json n =
                s.machines->matching(fleet::RuleLanguage::parseCondition("not disk.free < 10 GB").expr, s.now);
            UPDRAFT_COMPARE(n["machines"].size(), std::size_t(1));
            UPDRAFT_COMPARE(n["machines"][0]["id"].asString(), Store::kOther);
        }
    }

    void theApiRepeatsTheConditionAndNamesTheMistake()
    {
        const Api api;
        api.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 4)));
        api.report(telemetry(Store::kOther, "Roomy", Json().set("disk.free_gb", 400)));
        const auto ask = [&](const std::string& where)
        {
            return api.call("GET", "/admin/machines?where=" + base::Url::percentEncode(where));
        };

        const std::string where = "disk.free < 10 GB and machine.platform contains \"mac\"";
        const auto a = ask(where);
        UPDRAFT_COMPARE(a.status, 200);
        const Json found = Json::parse(a.body).value_or(Json());
        UPDRAFT_COMPARE(found["where"].asString(), where);
        UPDRAFT_COMPARE(found["machines"].size(), std::size_t(1));
        REQUIRE(found.contains("undetermined"));
        const auto bad = ask("disk.fre < 10 GB");
        UPDRAFT_COMPARE(bad.status, 400);
        REQUIRE_MESSAGE(Text::contains(bad.body, "column 1: disk has no field"), bad.body.c_str());
        UPDRAFT_COMPARE(ask("").status, 400); // asked for, and empty: not "everybody"
        UPDRAFT_COMPARE(api.get("/admin/machines")["machines"].size(), std::size_t(2));
        REQUIRE(!api.get("/admin/machines").contains("where"));
        UPDRAFT_COMPARE(api.call("GET", "/admin/machines?where=x", {}, "WRONG").status, 401);
    }

    void updraftctlFindsAndPushesToWhatItFound()
    {
        const Api api;
        api.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 4)));
        api.report(telemetry(Store::kOther, "Roomy", Json().set("disk.free_gb", 400)));
        const auto listed = api.ctl({ "machines", "--where", "disk.free < 10 GB" });
        UPDRAFT_COMPARE(listed.code, 0);
        REQUIRE_MESSAGE((Text::contains(listed.out, "Low") && !Text::contains(listed.out, "Roomy")),
                        listed.out.c_str());
        REQUIRE(Text::contains(listed.err, "1 machine matches"));
        const auto bad = api.ctl({ "machines", "--where", "disk.free <" });
        UPDRAFT_COMPARE(bad.code, 1);
        REQUIRE_MESSAGE(Text::contains(bad.err, "column "), bad.err.c_str());

        test::TempDir dir;
        auto push = approvedBySomebody(dir.path(), { "push", "--action", "check-now" });
        push.push_back("--where");
        const auto with = [&](std::initializer_list<std::string> more)
        {
            auto a = push;
            a.insert(a.end(), more);
            return api.ctl(a, true);
        };

        const auto none = with({ "disk.free < 1 GB" });
        UPDRAFT_COMPARE(none.code, 1);
        REQUIRE_MESSAGE(Text::contains(none.err, "nothing was approved or sent"), none.err.c_str());
        UPDRAFT_COMPARE(with({ "disk.free < 10 GB", "--all" }).code, 2);
        UPDRAFT_COMPARE(api.get("/admin/commands")["commands"].size(), std::size_t(0));
        const auto sent = with({ "disk.free < 10 GB" });
        REQUIRE_MESSAGE(sent.code == 0, sent.err.c_str());
        REQUIRE_MESSAGE(Text::contains(sent.err, Store::kMachine + "  Low"),
                        sent.err.c_str()); // said before it is signed
        const Json c = api.get("/admin/commands")["commands"][0];
        REQUIRE_MESSAGE((Text::contains(c.dump(), Store::kMachine) && !Text::contains(c.dump(), Store::kOther)),
                        c.dump().c_str());
    }

    // ---- tags and notes --------------------------------------------------------------------------------------------

    void tagsAreTheServersWordAndAnswerConditions()
    {
        for (const std::string& url : Store::urls())
        {
            const Store s(url);
            // a machine that claims a tag does not get it
            s.report(telemetry(Store::kMachine, "Low",
                               Json().set("disk.free_gb", 4).set("tag.lab.set", true).set("tag.vip.set", 1)),
                     0);
            s.report(telemetry(Store::kOther, "Roomy", Json().set("disk.free_gb", 400)), 0);
            const auto matching = [&](const std::string& where)
            {
                const auto c = fleet::RuleLanguage::parseCondition(where);
                REQUIRE_MESSAGE(c.ok(), c.problem().c_str());
                const Json r = s.machines->matching(c.expr, s.now);
                UPDRAFT_COMPARE(r["undetermined"].asInt(), std::int64_t(0)); // the server knows every tag: no is no
                std::vector<std::string> ids;

                for (const Json& m : r["machines"].array())
                {
                    ids.push_back(m["id"].asString());
                }

                return ids;
            };

            using Ids = std::vector<std::string>;
            UPDRAFT_COMPARE(matching("tag.lab.set == true"), Ids{});
            UPDRAFT_COMPARE(s.count("SELECT COUNT(*) FROM telemetry_history WHERE metric LIKE 'tag.%'"),
                            std::int64_t(0));
            const MachineAbout about(*s.db);
            std::string why;
            const auto change = [&](const std::string& body)
            {
                const auto c = MachineAbout::Change::parse(*Json::parse(body), &why);
                REQUIRE_MESSAGE(c, why.c_str());
                return *c;
            };

            REQUIRE_MESSAGE(about.change({ Store::kMachine, Store::kOther }, change(R"({"add":["lab","vip"]})"), {},
                                         "alex", s.now, &why),
                            why.c_str());
            REQUIRE(
                about.change({ Store::kOther }, change(R"({"remove":["lab"],"add":["old"]})"), {}, "sam", s.now, &why));
            UPDRAFT_COMPARE(matching("tag.lab.set == true"), Ids{ Store::kMachine });
            UPDRAFT_COMPARE(matching("not tag.lab.set == true"), Ids{ Store::kOther });
            UPDRAFT_COMPARE(matching("tag.lab.set != true"), Ids{ Store::kOther });
            UPDRAFT_COMPARE(matching("tag.lab.set exists"), Ids{ Store::kMachine });
            UPDRAFT_COMPARE(matching("tag.lab.set missing"), Ids{ Store::kOther });
            UPDRAFT_COMPARE(matching(fleet::MachineTags::condition({ "lab", "old" })).size(), std::size_t(2));
            const Json m = s.machines->machine(Store::kOther, s.now);
            UPDRAFT_COMPARE(m["tags"].dump(), std::string(R"(["old","vip"])"));
            UPDRAFT_COMPARE(m["about_by"].asString(), std::string("sam"));

            // one that would have too many tags stops all of it
            std::string many = R"({"add":["t0")";

            for (int i = 1; i < 20; ++i)
            {
                many += ",\"t" + std::to_string(i) + "\"";
            }

            REQUIRE(!about.change({ Store::kOther, Store::kMachine }, change(many + "]}"), {}, "alex", s.now, &why));
            REQUIRE(Text::contains(why, "at most 20"));
            UPDRAFT_COMPARE(s.machines->machine(Store::kOther, s.now)["tags"].size(), std::size_t(2));
            // nothing left to say: nothing is kept
            REQUIRE(about.change({ Store::kOther }, change(R"({"tags":[]})"), {}, "alex", s.now, &why));
            REQUIRE(!s.machines->machine(Store::kOther, s.now).contains("tags"));
            UPDRAFT_COMPARE(s.rows("machine_about"), std::int64_t(1));
        }
    }

    void theApiChangesTagsAndNotesAndRecordsIt()
    {
        const Api api;
        api.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 4)));
        api.report(telemetry(Store::kOther, "Roomy", Json().set("disk.free_gb", 400)));
        const std::string about = "/admin/machines/" + Store::kMachine + "/about";
        UPDRAFT_COMPARE(api.call("PUT", about, R"({"tags":["lab"],"note":"Under the desk.\nAsk SECRET-NAME"})").status,
                        200);
        const Json m = api.get("/admin/machines/" + Store::kMachine);
        UPDRAFT_COMPARE(m["note"].asString(), std::string("Under the desk.\nAsk SECRET-NAME"));
        UPDRAFT_COMPARE(m["about_by"].asString(), std::string("shared admin token"));
        UPDRAFT_COMPARE(api.call("PUT", about, R"({"note":""})").status, 200); // the tags stay
        UPDRAFT_COMPARE(api.get("/admin/machines/" + Store::kMachine)["tags"].size(), std::size_t(1));

        const std::string longTag(41, 'a'), longNote(501, 'n');
        for (const std::string& bad :
        {
            std::string("[]"), std::string("{}"), std::string(R"({"tags":"lab"})"), std::string(R"({"tags":["Lab"]})"),
            std::string(R"({"tags":["a b"]})"), std::string(R"({"tags":["a","a"]})"),
            "{\"tags\":[\"" + longTag + "\"]}", "{\"note\":\"" + longNote + "\"}", std::string(R"({"note":"\u0007"})"),
            std::string(R"({"tags":["a"],"add":["b"]})")
        })
        {
            REQUIRE_MESSAGE(api.call("PUT", about, bad).status == 400, bad.c_str());
        }

        UPDRAFT_COMPARE(api.call("PUT", "/admin/machines/aaaaaaaaaaaaaaaa/about", R"({"tags":["lab"]})").status, 404);
        // several: all or none
        UPDRAFT_COMPARE(api.call("POST", "/admin/tags",
                                 R"({"machines":[")" + Store::kOther + R"(","aaaaaaaaaaaaaaaa"],"add":["x"]})")
                            .status,
                        404);
        REQUIRE(!api.get("/admin/machines/" + Store::kOther).contains("tags"));
        UPDRAFT_COMPARE(api.call("POST", "/admin/tags", R"({"machines":[],"add":["x"]})").status, 400);
        UPDRAFT_COMPARE(
            api.call("POST", "/admin/tags", R"({"machines":[")" + Store::kOther + R"("],"note":"x"})").status, 400);

        const auto audit = api.call("GET", "/admin/audit?after=0&limit=500").body;
        REQUIRE(Text::contains(audit, "tags-changed"));
        REQUIRE_MESSAGE(!Text::contains(audit, "SECRET-NAME"),
                        audit.c_str()); // what a note says is not repeated in the record
    }

    // ---- disks ----------------------------------------------------------------------------------------------------

    void rulesAskForDisksAndTheOwnerTakesThemBack()
    {
        for (const std::string& url : Store::urls())
        {
            const Store s(url);
            s.report(telemetry(Store::kMachine, "Full", Json().set("cpu.percent", 1)), 0);
            s.report(telemetry(Store::kOther, "Says nothing", Json().set("cpu.percent", 1)), 0);
            const auto store = [&](const Json& r)
            {
                return s.reports->store(Json(Json::Array{ r }), s.now);
            };

            UPDRAFT_COMPARE(store(disksReport(Store::kMachine, 100, 95)), 1);
            UPDRAFT_COMPARE(store(disksReport("../x", 100, 95)), 0);
            UPDRAFT_COMPARE(store(disksReport(Store::kMachine, 100, 95).set("report", "x")),
                            0); // refused, and what was there stays
            const Json one = s.machines->machine(Store::kMachine, s.now);
            UPDRAFT_COMPARE(one["disks"]["volumes"][0]["used_gb"].asNumber(), 95.0);
            UPDRAFT_COMPARE(one["facts"]["disks.fullest_percent"].asInt(), std::int64_t(95));
            UPDRAFT_COMPARE(one["facts"]["volume.system.free_gb"].asNumber(), 5.0);
            REQUIRE(s.machines->machine(Store::kOther, s.now)["disks"].isNull());
            UPDRAFT_COMPARE(store(Json().set("type", "disks").set("machine", Store::kMachine)), 1);
            REQUIRE(s.machines->machine(Store::kMachine, s.now)["disks"].isNull());
            REQUIRE(!s.machines->machine(Store::kMachine, s.now)["facts"].contains("disks.failing"));
        }
    }

    void howTheSystemsSettingsStand()
    {
        for (const std::string& url : Store::urls())
        {
            const Store s(url);
            s.report(telemetry(Store::kMachine, "Desk", Json().set("cpu.percent", 1)), 0);
            const auto store = [&](const char* report)
            {
                return s.reports->store(Json(Json::Array
                {
                    Json()
                        .set("type", "system")
                        .set("machine", Store::kMachine)
                        .set("report", *Json::parse(report))
                }),
                                        s.now);
            };

            UPDRAFT_COMPARE(
                store(
                    R"j({"at":"1","states":{"firewall":{"state":"failed","why":"no-rule: sshd (22/tcp)"},"service:web":{"state":"in-place"}},"events":[]})j"),
                1);
            UPDRAFT_COMPARE(store(R"({"at":"2","states":{"door":{"state":"in-place"}},"events":[]})"), 0);
            const Json one = s.machines->machine(Store::kMachine, s.now);
            UPDRAFT_COMPARE(one["system"]["firewall"]["why"].asString(), std::string("no-rule: sshd (22/tcp)"));
            UPDRAFT_COMPARE(one["facts"]["kept.differing"].asInt(), std::int64_t(1));
            UPDRAFT_COMPARE(one["facts"]["setting.service.web.state"].asString(), std::string("in-place"));
            UPDRAFT_COMPARE(store("null"), 1); // none of it is kept any longer
            REQUIRE((s.machines->machine(Store::kMachine, s.now)["system"].isNull() &&
                     !s.machines->machine(Store::kMachine, s.now)["facts"].contains("kept.differing")));
        }
    }

    // ---- waking ---------------------------------------------------------------------------------------------------

    void aSleepingMachineIsMatchedWithOneThatCanWakeIt()
    {
        for (const std::string& url : Store::urls())
        {
            const Store s(url);
            const auto wakeable = [&](const Json& r)
            {
                return s.reports->store(Json(Json::Array{ r }), s.now);
            };

            s.report(telemetry(Store::kMachine, "Lobby", Json().set("cpu.percent", 1)), 30);
            s.report(telemetry(Store::kOther, "Always on", Json().set("cpu.percent", 1)), 0);
            s.report(telemetry(kThird, "Elsewhere", Json().set("cpu.percent", 1)), 30);
            const std::string mac = "a4:83:e7:01:02:03";
            UPDRAFT_COMPARE(wakeable(wakeReport(Store::kMachine, "office", { mac }, false)), 1);
            UPDRAFT_COMPARE(wakeable(wakeReport(Store::kOther, "office", {}, true)), 1);
            UPDRAFT_COMPARE(wakeable(wakeReport(kThird, "attic", { "a4:83:e7:01:02:04" }, true)),
                            1); // may send, but sleeps itself

            for (const Json& bad :
            {
                wakeReport(Store::kMachine, "two words", { mac }, false),
                wakeReport(Store::kMachine, "office", { "nope" }, false), wakeReport("../x", "office", { mac }, false),
                wakeReport(Store::kMachine, "office", { mac }, false).set("send", "yes"),
                wakeReport(Store::kMachine, "office", { mac }, false).set("network", 5)
            })
            {
                UPDRAFT_COMPARE(wakeable(bad), 0);
            }

            const auto plan = [&](const std::vector<std::string>& ids)
            {
                fleet::WakePlan p;
                REQUIRE(fleet::WakePlan::read(WakeStore(*s.db).plan(ids, s.machines->machines(s.now)["machines"]), &p));
                return p;
            };

            const auto p = plan({ Store::kMachine, Store::kOther, kThird, "aaaaaaaaaaaaaaaa" });
            UPDRAFT_COMPARE(p.sends.size(), std::size_t(1));
            UPDRAFT_COMPARE(p.sends[0].sender, Store::kOther);
            UPDRAFT_COMPARE(p.sends[0].wake.macs, std::vector<std::string>{ mac });
            UPDRAFT_COMPARE(p.missing.size(), std::size_t(2));
            UPDRAFT_COMPARE(p.missing[0].why, std::string("is online"));
            REQUIRE(Text::contains(p.missing[1].why, "attic"));
            // an address shows up nowhere else
            REQUIRE(!Text::contains(
                s.machines->machine(Store::kMachine, s.now).dump() + s.machines->machines(s.now).dump(), mac));
            // turned off by the owner
            UPDRAFT_COMPARE(wakeable(wakeReport(Store::kMachine, "", {}, false)), 1);
            REQUIRE(Text::contains(plan({ Store::kMachine }).missing[0].why, "report.wake"));
        }
    }

    void updraftctlWakesThroughAnotherMachine()
    {
        const AgeingApi w;
        w.api.report(telemetry(Store::kMachine, "Lobby", Json().set("cpu.percent", 1)));
        w.api.report(telemetry(Store::kOther, "Always on", Json().set("cpu.percent", 1)));
        w.api.report(wakeReport(Store::kMachine, "office", { "a4:83:e7:01:02:03" }, false));
        w.api.report(wakeReport(Store::kOther, "office", {}, true));
        w.lastSeenDaysAgo(Store::kMachine, 30);
        const auto dry = w.api.ctl(approvedBySomebody(w.dir.path(), { "wake", Store::kMachine, "--dry-run" }));
        REQUIRE_MESSAGE(dry.code == 0, dry.err.c_str());
        const std::string payload =
            base::Crypto::fromBase64Up(Json::parse(dry.out).value_or(Json())["payload"].asString(), 65536).value_or("");
        REQUIRE_MESSAGE((Text::contains(payload, Store::kOther) && Text::contains(payload, "a4:83:e7:01:02:03") &&
                         !Text::contains(payload, Store::kMachine)),
                        payload.c_str());

        const auto sent = w.api.ctl(approvedBySomebody(w.dir.path(), { "wake", Store::kMachine }));
        REQUIRE_MESSAGE(sent.code == 0, sent.err.c_str());
        const std::string listed = w.api.call("GET", "/admin/commands").body,
                          audit = w.api.call("GET", "/admin/audit?after=0&limit=500").body;
        REQUIRE_MESSAGE(Text::contains(listed, "1 address"), listed.c_str());
        REQUIRE((!Text::contains(listed, "a4:83:e7") &&
                 !Text::contains(audit, "a4:83:e7"))); // viewers read the first, the second is kept long

        const auto awake = w.api.ctl(approvedBySomebody(w.dir.path(), { "wake", Store::kOther }));
        UPDRAFT_COMPARE(awake.code, 1);
        REQUIRE_MESSAGE(Text::contains(awake.err, "Always on is online"), awake.err.c_str());
        UPDRAFT_COMPARE(w.api.call("GET", "/admin/wake").status, 400);
    }

    // ---- exceptions -----------------------------------------------------------------------------------------------

    static constexpr const char* kDiskRule =
        R"({"rules":[{"id":"disk","title":"Disk","fact":"disk.free_gb","op":"ge","value":10}]})";

    void anExceptionCountsAsNeitherFailingNorCompliant()
    {
        for (const std::string& url : Store::urls())
        {
            const Store s(url);
            s.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 4)), 0);
            s.report(telemetry(Store::kOther, "Roomy", Json().set("disk.free_gb", 400)), 0);
            s.report(telemetry(kThird, "Silent", Json().set("cpu.percent", 1)), 0);
            std::string why;
            const auto rules = [&](const std::string& json)
            {
                const Json j = *Json::parse(json);
                REQUIRE_MESSAGE(s.machines->setRules(j["rules"], &why), why);
            };

            rules(kDiskRule);
            const ExceptionStore store(*s.db);

            for (const std::string& m : { Store::kMachine, Store::kOther, kThird })
            {
                REQUIRE(
                    store.save({ "disk", m, "New disk ordered", "2026-12-24", "alice", "2026-12-21T12:00:00Z" }, &why));
            }

            const auto rule = [&](base::TimePoint now)
            {
                return s.machines->compliance(now)["rules"][0];
            };

            const Json r = rule(s.now);
            UPDRAFT_COMPARE(r["fail"].asInt(), std::int64_t(0));
            UPDRAFT_COMPARE(r["pass"].asInt(), std::int64_t(1));
            UPDRAFT_COMPARE(r["unknown"].asInt(), std::int64_t(1)); // an exception does not hide what nobody knows
            UPDRAFT_COMPARE(r["excepted"].asInt(), std::int64_t(1));
            UPDRAFT_COMPARE(r["failing"].size(), std::size_t(0));
            UPDRAFT_COMPARE(r["excepted_machines"][0]["reason"].asString(), std::string("New disk ordered"));
            const Json m = s.machines->machine(Store::kMachine, s.now);
            UPDRAFT_COMPARE(m["compliance"]["excepted"].asInt(), std::int64_t(1));
            UPDRAFT_COMPARE(m["compliance"]["rate"].asNumber(), 0.0);
            UPDRAFT_COMPARE(m["findings"][0]["verdict"].asString(), std::string("Excepted"));
            UPDRAFT_COMPARE(m["findings"][0]["until"].asString(), std::string("2026-12-24"));

            // its time is up, also before anything tidied it away
            const auto later = s.now + std::chrono::hours(24 * 4);
            UPDRAFT_COMPARE(rule(later)["fail"].asInt(), std::int64_t(1));
            UPDRAFT_COMPARE(store.takeEnded(s.now).size(), std::size_t(0));
            UPDRAFT_COMPARE(store.takeEnded(later).size(), std::size_t(3));
            REQUIRE(store.all().empty());

            // a new title keeps it; another test does not
            REQUIRE(store.save({ "disk", Store::kMachine, "x", "2026-12-24", "alice", "2026-12-21T12:00:00Z" }, &why));
            rules(R"({"rules":[{"id":"disk","title":"Free space","fact":"disk.free_gb","op":"ge","value":10}]})");
            UPDRAFT_COMPARE(store.all().size(), std::size_t(1));
            rules(R"({"rules":[{"id":"disk","title":"Free space","fact":"disk.free_gb","op":"ge","value":20}]})");
            REQUIRE(store.all().empty());
        }
    }

    void exceptionsAreMadeAndEndedThroughTheApi()
    {
        const Api api;
        api.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 4)));
        REQUIRE(api.call("PUT", "/admin/rules", kDiskRule).status == 200);
        const std::string path = "/admin/exceptions/disk/" + Store::kMachine,
                          until = fleet::RuleException::day(base::Time::now() + std::chrono::hours(48));
        const std::string body = Json().set("reason", "SECRET-REASON").set("until", until).dump();
        UPDRAFT_COMPARE(api.call("PUT", path, body).status, 200);
        UPDRAFT_COMPARE(api.get("/admin/exceptions")["exceptions"][0]["until"].asString(), until);
        UPDRAFT_COMPARE(api.get("/admin/compliance")["rules"][0]["excepted"].asInt(), std::int64_t(1));
        UPDRAFT_COMPARE(api.call("PUT", "/admin/exceptions/nope/" + Store::kMachine, body).status, 404);
        UPDRAFT_COMPARE(api.call("PUT", "/admin/exceptions/disk/aaaaaaaaaaaaaaaa", body).status, 404);
        UPDRAFT_COMPARE(api.call("PUT", path, R"({"reason":"x","until":"2001-01-01"})").status, 400);
        UPDRAFT_COMPARE(api.call("PUT", path, "[]").status, 400);
        UPDRAFT_COMPARE(api.call("DELETE", path).status, 200);
        UPDRAFT_COMPARE(api.call("DELETE", path).status, 404);
        UPDRAFT_COMPARE(api.call("PUT", path, body).status, 200);
        REQUIRE(api.call("PUT", "/admin/rules", R"({"rules":[]})").status ==
                200); // the rule goes, and says what went with it
        UPDRAFT_COMPARE(api.get("/admin/exceptions")["exceptions"].size(), std::size_t(0));
        const std::string audit = api.call("GET", "/admin/audit?after=0&limit=500").body;

        for (const char* said : { "exception-made", "ended by hand", "the rule changed" })
        {
            REQUIRE_MESSAGE(Text::contains(audit, said), said);
        }

        REQUIRE(!Text::contains(audit, "SECRET-REASON"));
    }

    void complianceIsCountedByDay()
    {
        for (const std::string& url : Store::urls())
        {
            const Store s(url);
            s.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 4)), 0);
            s.report(telemetry(Store::kOther, "Roomy", Json().set("disk.free_gb", 400)), 0);
            std::string why;
            const Json rules = *Json::parse(
                R"([{"id":"disk","title":"D","fact":"disk.free_gb","op":"ge","value":10},{"id":"cpu","title":"C","fact":"cpu.percent","op":"lt","value":90}])");
            REQUIRE_MESSAGE(s.machines->setRules(rules, &why), why);
            const ComplianceHistory h(*s.db);
            const auto count = [&](int daysAgo)
            {
                REQUIRE(h.note(s.machines->compliance(s.now), s.daysAgo(daysAgo)));
            };

            count(ComplianceHistory::kKeptDays + 2); // too old once yesterday is counted
            count(3);
            count(1); // the server did not run the day between: nothing is made up for it
            s.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 40)), 0);
            count(1); // the last count of a day stands
            const Json now = s.machines->rules(), disk = h.read("disk", now), all = h.read("", now);
            UPDRAFT_COMPARE(disk["days"].size(), std::size_t(2));
            UPDRAFT_COMPARE(disk["days"][0]["day"].asString(), std::string("2026-12-18"));
            UPDRAFT_COMPARE(disk["days"][0]["fail"].asInt(), std::int64_t(1));
            UPDRAFT_COMPARE(disk["days"][1]["day"].asString(), std::string("2026-12-20"));
            UPDRAFT_COMPARE(disk["days"][1]["pass"].asInt(), std::int64_t(2));
            UPDRAFT_COMPARE(all["days"][1]["unknown"].asInt(), std::int64_t(2));
            REQUIRE(s.machines->setRules(
                *Json::parse(R"([{"id":"disk","title":"D","fact":"disk.free_gb","op":"ge","value":10}])"), &why));
            UPDRAFT_COMPARE(h.read("", s.machines->rules())["days"][1]["unknown"].asInt(),
                            std::int64_t(0)); // of the rules there are
        }
    }

    void theServerCountsByItself()
    {
        const Store s("sqlite::memory:");
        std::string why;
        REQUIRE(s.machines->setRules(
            *Json::parse(R"([{"id":"disk","title":"D","fact":"disk.free_gb","op":"ge","value":10}])"), &why));
        s.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 4)), 0);
        REQUIRE(ExceptionStore(*s.db).save(
            { "disk", Store::kMachine, "x", "2026-12-21", "alice", "2026-12-21T12:00:00Z" }, &why));
        int told = 0;
        FleetCare care(*s.db, *s.machines, *s.audit,
                       [&](std::initializer_list<std::string>)
                       {
                           ++told;
                       });
        const auto day = [&](std::size_t i)
        {
            return ComplianceHistory(*s.db).read("disk", s.machines->rules())["days"][i];
        };

        care.tick(s.now);
        UPDRAFT_COMPARE(day(0)["excepted"].asInt(), std::int64_t(1));
        UPDRAFT_COMPARE(told, 0);
        care.tick(s.now + std::chrono::hours(12)); // midnight: the exception is over, and consoles hear of it
        UPDRAFT_COMPARE(told, 1);
        UPDRAFT_COMPARE(day(1)["fail"].asInt(), std::int64_t(1));
        const Api api;
        UPDRAFT_COMPARE(api.get("/admin/compliance/history")["days"].size(), std::size_t(0));
        UPDRAFT_COMPARE(api.call("GET", "/admin/compliance/history?rule=nope").status, 404);
    }

    void updraftctlExceptsAMachine()
    {
        const Api api;
        api.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 4)));
        REQUIRE(api.call("PUT", "/admin/rules", kDiskRule).status == 200);
        UPDRAFT_COMPARE(api.ctl({ "compliance", "--fail-on-noncompliant" }).code, 1);
        UPDRAFT_COMPARE(api.ctl({ "except", "--rule", "disk", "--machine", Store::kMachine }).code, 2);
        const std::string until = fleet::RuleException::day(base::Time::now() + std::chrono::hours(48));
        const auto made = api.ctl(
        {
            "except", "--rule", "disk", "--machine", Store::kMachine, "--until", until, "--reason", "New disk ordered"
        });
        REQUIRE_MESSAGE(made.code == 0, made.err);
        const auto csv = api.ctl({ "compliance", "--csv" });
        REQUIRE_MESSAGE(Text::contains(csv.out, "\"Excepted\",\"" + Store::kMachine + "\""), csv.out);
        REQUIRE(api.ctl({ "machines", "--csv" }).out.starts_with("machine,label,"));
        const auto now = api.ctl({ "compliance", "--fail-on-noncompliant" });
        REQUIRE_MESSAGE(
            (now.code == 0 && Text::contains(now.out, "excepted 1") && Text::contains(now.out, "New disk ordered")),
            now.out);
        REQUIRE(Text::contains(api.ctl({ "except" }).out, "disk  " + Store::kMachine + "  until " + until));
        UPDRAFT_COMPARE(api.ctl({ "except", "--rule", "disk", "--machine", Store::kMachine, "--end" }).code, 0);
        UPDRAFT_COMPARE(api.ctl({ "compliance", "--fail-on-noncompliant" }).code, 1);
    }

    void updraftctlTakesPartOfAnIdOrALabel()
    {
        const Api api;
        const std::string near = Store::kMachine.substr(0, 8) + "99999999";

        for (const auto& [id, label] :
             { std::pair{ Store::kMachine, "Low" }, { near, "Twin" }, { Store::kOther, "Twin" } })
        {
            api.report(telemetry(id, label, Json().set("disk.free_gb", 4)));
        }

        REQUIRE(api.call("PUT", "/admin/rules", kDiskRule).status == 200);
        const std::string until = fleet::RuleException::day(base::Time::now() + std::chrono::hours(48));
        const auto except = [&](const std::string& m)
        {
            return api.ctl({ "except", "--rule", "disk", "--machine", m, "--until", until, "--reason", "r" });
        };

        for (const std::string& m : { Store::kOther.substr(0, 12), std::string("Low") })
        {
            REQUIRE_MESSAGE(except(m).code == 0, except(m).err);
        }

        const std::string kept = api.ctl({ "except" }).out;
        REQUIRE_MESSAGE((Text::contains(kept, Store::kOther) && Text::contains(kept, Store::kMachine) &&
                         !Text::contains(kept, near)),
                        kept);

        // two of them, none, and too short to mean one
        for (const auto& [m, why] :
        {
            std::pair{ Store::kMachine.substr(0, 8), "could be 2 machines" },
            { std::string("Twin"), "could be 2 machines" },
            { std::string("abcdef12"), "no machine is" },
            { Store::kOther.substr(0, 5), "no machine is" }
        })
        {
            const auto r = except(m);
            REQUIRE_MESSAGE((r.code == 1 && Text::contains(r.err, why)), r.err);
        }
    }

    // ---- forgetting a machine -------------------------------------------------------------------------------------

    void aForgottenMachineLeavesNothingButItsReports()
    {
        for (const std::string& url : Store::urls())
        {
            const Store s(url);
            const auto install = [&](const std::string& m)
            {
                return Json()
                    .set("machine", m)
                    .set("product", "acme")
                    .set("version", "1.2.3")
                    .set("outcome", "succeeded");
            };

            const auto state = [&](const std::string& m)
            {
                return Json()
                    .set("type", "state")
                    .set("machine", m)
                    .set("products", Json::Array{ Json().set("product", "acme").set("installed", "1.2.3") });
            };

            for (const std::string& m : { Store::kMachine, Store::kOther })
            {
                s.report(telemetry(m, "Gone", Json().set("disk.free_gb", 4)), 0);
                s.report(install(m), 0);
                s.report(state(m), 0);
                s.report(wakeReport(m, "office", { "a4:83:e7:01:02:03" }, false), 0);
                std::string why;
                REQUIRE(ExceptionStore(*s.db).save({ "disk", m, "x", "2026-12-24", "alice", "2026-12-21T12:00:00Z" },
                                                   &why));
                s.report(Json()
                             .set("type", "state")
                             .set("machine", m)
                             .set("platform", "macos-arm64")
                             .set("agent", "1.0.0")
                             .set("hostname", "mac")
                             .set("products", Json(Json::Array{})),
                         0);
                s.report(
                    Json().set("type", "trust").set("machine", m).set("root", std::string(64, 'a')).set("serial", 0),
                    0);
                s.report(disksReport(m, 100, 40), 0);
                REQUIRE(s.db->execute(
                    "INSERT INTO machine_about(machine, tags, note, changed, changed_by) VALUES (?,?,?,?,?)",
                    { m, "lab", "note", "2026-12-21T12:00:00Z", "alice" }));
                REQUIRE(s.db->execute(
                    "INSERT INTO enrolled_machines(machine, key, before_key, access, code, check_value, chain, vouch, certificate, enrolled, asked, ledger) VALUES (?,'','','open','','','','','','','','')",
                    { m }));
                REQUIRE(s.db->execute(
                    "INSERT INTO assignment_machines(assignment, machine, number, since, automatic, done) VALUES (1,?,7,'2026-12-21T12:00:00Z',0,0)",
                    { m }));
                AlertStore alerts(*s.db);
                AlertStore::Alert a;
                a.machine = m;
                a.since = "2026-12-21T12:00:00Z";
                REQUIRE((alerts.add(a) && alerts.silence({ m, "", "2027-01-01T00:00:00Z", "oscar" })));
                alerts.setOnLine(m, true);
                REQUIRE(s.db->execute(
                    "INSERT INTO help_requests(machine, request, received, body, state, who, changed) VALUES (?,'0011223344556677','2026-12-21T12:00:00Z','{}','sent','','2026-12-21T12:00:00Z')",
                    { m }));
                REQUIRE(s.db->execute(
                    "INSERT INTO machine_admin_terms(machine, term, received, changed, state, body) VALUES (?,'0011223344556677','2026-12-21T12:00:00Z','2026-12-21T12:00:00Z','ended','{}')",
                    { m }));
                REQUIRE(s.db->execute(
                    "INSERT INTO software_declined(machine, package, declined) VALUES (?,'figma','2026-12-21T12:00:00Z')",
                    { m }));
            }

            const auto counted = [&]
            {
                return FleetSummary(*s.db).build({}, s.now)["products"][0]["machines"].asInt();
            };

            UPDRAFT_COMPARE(counted(), std::int64_t(2));
            const ForgottenMachines forgotten(*s.db);
            REQUIRE(forgotten.forget(Store::kMachine, s.now));
            REQUIRE(forgotten.forget(Store::kMachine, s.now)); // twice does no harm

            for (const char* table :
                 {
                     "machine_telemetry", "telemetry_history", "machine_state", "machine_names", "machine_trust",
                     "machine_wake", "machine_disks", "machine_about", "rule_exceptions", "enrolled_machines",
                     "assignment_machines", "software_declined", "alerts", "alert_silences", "machine_lines",
                     "help_requests", "machine_admin_terms"
                 })
            {
                const std::string of = std::string("SELECT COUNT(*) FROM ") + table + " WHERE machine = ?";
                REQUIRE_MESSAGE(s.count(of.c_str(), { Store::kMachine }) == 0, table);
                REQUIRE_MESSAGE(s.count(of.c_str(), { Store::kOther }) > 0, table);
            }

            UPDRAFT_COMPARE(s.count("SELECT COUNT(*) FROM reports WHERE machine = ?", { Store::kMachine }),
                            std::int64_t(1)); // a staged rollout still counts it
            UPDRAFT_COMPARE(counted(), std::int64_t(1));
            REQUIRE(!s.machines->known().contains(Store::kMachine));

            s.report(telemetry(Store::kMachine, "Back", Json().set("disk.free_gb", 4)), 0);
            UPDRAFT_COMPARE(counted(), std::int64_t(2));
            UPDRAFT_COMPARE(s.machines->machine(Store::kMachine, s.now)["tags"].size(), std::size_t(0));
        }
    }

    void onlyAnAdminForgetsAndOnlyWhatIsOffline()
    {
        test::TempDir dir;
        test::AccountsServer s(dir.filePath("fleet.sqlite"));
        s.start();
        s.add("alice", accounts::Role::Admin);
        s.add("oscar", accounts::Role::Operator);
        const std::string alice = s.token("alice"), path = "/admin/machines/" + Store::kMachine;
        UPDRAFT_COMPARE(s.call("POST", "/v1/report", "",
                               Json().set("reports", Json::Array
                               {
                                   telemetry(Store::kMachine, "Low",
                                             Json().set("disk.free_gb", 4))
                               }))
                            .status,
                        200);
        UPDRAFT_COMPARE(s.call("DELETE", path, alice).status, 409);
        std::string err;
        const auto db = db::Database::open("sqlite://" + dir.filePath("fleet.sqlite"), &err);
        REQUIRE_MESSAGE(db, err.c_str());
        REQUIRE(db->execute("UPDATE machine_telemetry SET received = ?",
                            { base::Time::toIso(base::Time::now() - std::chrono::days(30)) }));
        UPDRAFT_COMPARE(s.call("DELETE", path, s.token("oscar")).status, 403);
        const auto shared = s.call("DELETE", path, "shared");
        REQUIRE_MESSAGE((shared.status == 403 && Text::contains(shared.text, "person's admin account")),
                        shared.text.c_str());
        UPDRAFT_COMPARE(s.call("DELETE", "/admin/machines/" + Store::kOther, alice).status, 404);

        const auto ctl = [&](const std::vector<std::string>& ids)
        {
            std::vector<std::string> args{ "fleet", "forget" };
            args.insert(args.end(), ids.begin(), ids.end());
            args.insert(args.end(), { "--server", s.base(), "--token-file", ::updraft::test::tokenFile(alice) });
            test::Process p;
            p.start(UPDRAFTCTL_EXE, args);
            REQUIRE(p.waitForFinished(60000));
            return p.exitCode();
        };

        UPDRAFT_COMPARE(ctl({}), 2);
        UPDRAFT_COMPARE(ctl({ Store::kMachine }), 0);
        UPDRAFT_COMPARE(ctl({ Store::kMachine }), 1);
        UPDRAFT_COMPARE(s.call("GET", "/admin/machines", alice).body["machines"].size(), std::size_t(0));
        const std::string audit = s.call("GET", "/admin/audit?after=0&limit=500", alice).text;
        REQUIRE_MESSAGE((Text::contains(audit, "machine-forgotten") && Text::contains(audit, "alice")), audit.c_str());
    }

    // ---- a new machine's config, and why a machine does not answer ------------------------------------------------

    void initWritesAConfigWithEverythingOff()
    {
        test::TempDir d;
        const std::string file = d.path() + "/agent.json", root = d.path() + "/root.pem";
        const test::TestFleet fleet;
        REQUIRE(base::Fs::writeFileAtomic(root, fleet.root.front().pem()));
        const auto init = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(), { "fleet", "init", "-o", file });
            test::Process p;
            p.start(UPDRAFTCTL_EXE, args);
            REQUIRE(p.waitForFinished(60000));
            return p.exitCode();
        };

        UPDRAFT_COMPARE(init({ "--root", root }), 2); // no place for updates
        UPDRAFT_COMPARE(init({ "--policy-repo", "acme/policy", "--root", root, "--code", "ABC" }), 2); // no server
        UPDRAFT_COMPARE(
            init({ "--policy-repo", "acme/policy", "--root", file + ".nothing", "--product", "app=acme/app" }), 2);
        UPDRAFT_COMPARE(init({ "--policy-repo", "acme/policy", "--root", root, "--product", "app" }),
                        2); // GitHub needs its repository
        UPDRAFT_COMPARE(init({ "--source", "http://example.org/x", "--root", root, "--product", "app" }),
                        2); // not https
        REQUIRE(!base::Fs::existsAny(file));
        UPDRAFT_COMPARE(init(
        {
            "--policy-repo", "acme/policy", "--root", root, "--product", "app=acme/app", "--server",
            "https://fleet.example.org/", "--group", "lab"
        }),
                        0);
        const std::string text = base::Fs::readFile(file, 1 << 20).value();
        std::string why;
        const auto c = agent::AgentConfig::fromJson(text, &why);
        REQUIRE_MESSAGE(c, why);
        UPDRAFT_COMPARE(c->report.url, std::string("https://fleet.example.org/v1/report"));
        REQUIRE((c->products.size() == 1 && c->hostGroups == std::vector<std::string>{ "lab" } &&
                 c->rootCertificate == fleet.root.front().der()));
        REQUIRE(c->report.identify); // the one thing that is on: who it is
        REQUIRE(!(c->report.commands || c->report.telemetry || c->report.posture || c->report.live ||
                  c->report.installLogs));
        REQUIRE(!(c->scripts.enabled || c->downloads.enabled || c->collect.enabled || c->osUpdates.enabled));
        REQUIRE(!(c->vms.enabled || c->desktop.enabled || c->terminal.enabled || c->restart.enabled ||
                  c->netboot.enabled || c->wakeSend || c->nearby.serve));
        UPDRAFT_COMPARE(init({ "--policy-repo", "acme/other", "--root", root, "--product", "app=acme/app" }),
                        1); // never over one that is there
        UPDRAFT_COMPARE(base::Fs::readFile(file, 1 << 20).value(), text);

        // The least: a server and a code. The fleet's settings bring the rest.
        const std::string code =
            EnrolCode::from(base::Crypto::randomBytes(EnrolCode::kHalf), base::Crypto::generateKeyPair().secretKey)
                ->text();
        REQUIRE(base::Fs::remove(file));
        UPDRAFT_COMPARE(init({ "--root", root, "--server", "https://fleet.example.org", "--code", "no code" }), 2);
        UPDRAFT_COMPARE(init({ "--root", root, "--server", "https://fleet.example.org", "--code", code }), 0);
        const auto least = agent::AgentConfig::fromJson(base::Fs::readFile(file, 1 << 20).value(), &why);
        REQUIRE_MESSAGE(least, why);
        REQUIRE((least->products.empty() && least->enrolCode == code));

        REQUIRE(base::Fs::remove(file));
        UPDRAFT_COMPARE(init({ "--old", "--root", root, "--server", "https://fleet.example.org", "--code", code }),
                        2); // no TLS there
        UPDRAFT_COMPARE(init({ "--old", "--root", root, "--server", "http://192.0.2.7:8446", "--code", code }), 0);
        const base::Json old = *base::Json::parse(base::Fs::readFile(file, 1 << 20).value());
        UPDRAFT_COMPARE(old["source"]["url"].asString() + " " + old["report"]["url"].asString(),
                        std::string("http://192.0.2.7:8446/updates http://192.0.2.7:8446"));
    }

    void doctorSaysWhyAMachineDoesNotAnswer()
    {
        Api api;
        const std::string id = "abcdef0123456789";
        const test::Operator me = test::Operator::everything();
        const auto push = [&](fleet::CommandAction action, std::int64_t serial)
        {
            fleet::CommandTarget t;
            t.machines = { id };
            const auto built =
                action == fleet::CommandAction::RunScript
                    ? fleet::CommandBuilder::buildScript({ "bash", "true" }, t, base::Time::now(), serial)
                    : fleet::CommandBuilder::build(action, {}, {}, t, false, base::Time::now(), serial);
            REQUIRE_MESSAGE(built.command, built.error);
            const auto a = api.call("POST", "/admin/commands", test::SealedScripts::sign(*built.command, me));
            REQUIRE_MESSAGE(a.status == 200, a.body);
            return *built.command;
        };

        auto r = api.ctl({ "doctor", "nobody" });
        UPDRAFT_COMPARE(r.code, 1);
        REQUIRE_MESSAGE(Text::contains(r.out, "report.url"), r.out.c_str());
        api.report(telemetry(id, "Lab host", Json().set("disk.free_gb", 50)));
        r = api.ctl({ "doctor", "Lab host" });
        REQUIRE_MESSAGE((r.code == 0 && Text::contains(r.out, "Nothing wrong")), r.out.c_str());

        const auto script = push(fleet::CommandAction::RunScript, 0);
        api.report(Json()
                       .set("type", "command_result")
                       .set("machine", id)
                       .set("command", script.id)
                       .set("outcome", "refused")
                       .set("code", "scripts-off"));
        r = api.ctl({ "doctor", id });
        REQUIRE_MESSAGE((r.code == 1 && Text::contains(r.out, "turn on scripts.enabled")), r.out.c_str());
        push(fleet::CommandAction::CheckNow, script.serial);
        std::this_thread::sleep_for(std::chrono::milliseconds(1100)); // times are kept in seconds
        api.report(telemetry(id, "Lab host", Json().set("disk.free_gb", 51)));
        r = api.ctl({ "doctor", id });
        REQUIRE_MESSAGE(Text::contains(r.out, "report.commands"), r.out.c_str());

        // what was sent is given back as it was signed, and that is on the record
        const auto e = Json::parse(api.call("GET", "/admin/commands/" + script.id + "/envelope").body).value_or(Json());
        std::string why;
        REQUIRE_MESSAGE(fleet::SentCommand::read(e["envelope"].dump(), script.id, test::Operators::trust({ &me }),
                                                 base::Time::now(), &why),
                        why);
        REQUIRE(Text::contains(api.call("GET", "/admin/audit?after=0&limit=500").body, "envelope-read"));
        UPDRAFT_COMPARE(api.call("GET", "/admin/commands/cmd-nope/envelope").status, 404);
        UPDRAFT_COMPARE(api.call("GET", "/admin/commands/" + script.id + "/envelope", {}, "wrong").status, 401);
    }

    void onlyOperatorsReadAnApprovedCommand()
    {
        using accounts::Access;
        REQUIRE(accounts::EndpointTable::find("GET", "/admin/commands/cmd-1/envelope").endpoint->access ==
                Access::Operator);
    }

    // ---- metrics --------------------------------------------------------------------------------------------------

    void metricsHoldTotalsAndNothingAboutAMachine()
    {
        const std::string token = "0123456789abcdef-metrics";
        const Api api(
            [&]
            {
                FleetServer::Options o;
                o.metricsToken = token;
                return o;
            }());
        const auto report = [&](const Json& e)
        {
            REQUIRE(api.call("POST", "/v1/report", Json().set("reports", Json::Array{ e }).dump(), {}).status == 200);
        };

        report(telemetry(Store::kMachine, "SECRET-NAME", Json().set("disk.free_gb", 4))
                   .set("host_groups", Json::Array{ "secret-group" }));
        report(telemetry(Store::kOther, "Roomy", Json().set("disk.free_gb", 400)));
        report(Json()
                   .set("type", "state")
                   .set("machine", Store::kMachine)
                   .set("platform", "macos-arm64")
                   .set("agent", "1.2.0")
                   .set("products", Json::Array
                   {
                       Json()
                           .set("product", "acme")
                           .set("installed", "1.4.2")
                           .set("channel", "stable")
                           .set("install_mode", "auto")
                   }));
        REQUIRE(api.call("PUT", "/admin/rules",
                         R"({"rules":[{"id":"disk","title":"Disk","fact":"disk.free_gb","op":"ge","value":10}]})")
                    .status == 200);
        REQUIRE(api.call("PUT", "/admin/machines/" + Store::kMachine + "/about",
                         R"({"tags":["secret-tag"],"note":"SECRET-NOTE"})")
                    .status == 200);

        const auto a = api.call("GET", "/metrics", {}, token);
        UPDRAFT_COMPARE(a.status, 200);

        for (const char* line :
             {
                 "updraft_machines{presence=\"online\"} 2\n", "updraft_machines{presence=\"offline\"} 0\n",
                 "updraft_rule_machines{rule=\"disk\",verdict=\"fail\"} 1\n",
                 "updraft_rule_machines{rule=\"disk\",verdict=\"pass\"} 1\n",
                 "updraft_product_machines{product=\"acme\",version=\"1.4.2\"} 1\n",
                 "updraft_command_results{outcome=\"applied\"} 0\n", "updraft_live_agents 0\n",
                 "# TYPE updraft_database_bytes gauge\n"
             })
        {
            REQUIRE_MESSAGE(Text::contains(a.body, line), line << a.body);
        }

        REQUIRE(!Text::contains(a.body, "updraft_database_bytes 0\n"));

        for (const std::string& secret : { std::string("SECRET"), std::string("secret-"), Store::kMachine, token })
        {
            REQUIRE_MESSAGE(!Text::contains(a.body, secret), secret);
        }

        if (const char* file = std::getenv("UPDRAFT_METRICS_OUT"))
        {
            REQUIRE(base::Fs::writeFileAtomic(file, a.body)); // for promtool
        }

        // the same answer for a while, so that scraping costs nothing
        report(telemetry(kThird, "Third", Json().set("disk.free_gb", 1)));
        UPDRAFT_COMPARE(api.call("GET", "/metrics", {}, token).body, a.body);

        // one token for one thing
        for (const std::string& other : { std::string(), std::string("ADMIN-TOKEN") })
        {
            UPDRAFT_COMPARE(api.call("GET", "/metrics", {}, other).status, 401);
        }

        UPDRAFT_COMPARE(api.call("GET", "/admin/machines", {}, token).status, 401);
        UPDRAFT_COMPARE(api.call("POST", "/v1/report", R"({"reports":[]})", token).status, 401);
        UPDRAFT_COMPARE(api.call("POST", "/metrics", "{}", token).status, 405);
        REQUIRE(Text::contains(api.call("GET", "/admin/audit?after=0&limit=500").body, "metrics token"));
        UPDRAFT_COMPARE(Api().call("GET", "/metrics", {}, token).status, 404); // off by default
    }

    void theMetricsTokenIsItsOwn()
    {
        for (const auto& [token, says] : std::vector<std::pair<std::string, std::string>>
        {
            { "short", "16" },
            { "the-very-same-token-1", "differ" }
        })
        {
            FleetServer::Options o;
            o.adminToken = "the-very-same-token-1";
            o.metricsToken = token;
            FleetServer s(o);
            std::string err;
            REQUIRE(!s.start(&err));
            REQUIRE_MESSAGE(Text::contains(err, says), err);
        }

        test::TempDir dir;
        FleetServer::Options o;
        std::string err;
        REQUIRE(base::Fs::writeFileAtomic(dir.filePath("empty"), "\n"));
        REQUIRE(!HousekeepingOptions::set("metrics-token-file", dir.filePath("empty"), &o, &err)); // never silently off
        REQUIRE(base::Fs::writeFileAtomic(dir.filePath("token"), "0123456789abcdef\n"));
        REQUIRE(HousekeepingOptions::set("metrics-token-file", dir.filePath("token"), &o, &err));
        UPDRAFT_COMPARE(o.metricsToken, std::string("0123456789abcdef"));
        UPDRAFT_COMPARE(MetricsText::escaped("a\\b\"c\nd\x01"), std::string("a\\\\b\\\"c\\nd"));
    }

    void metricsCountOnEachDatabase()
    {
        for (const std::string& url : Store::urls())
        {
            const Store s(url);
            s.report(telemetry(Store::kMachine, "A", Json().set("cpu.percent", 1)), 0);
            std::mutex lock;
            FleetMetrics m("0123456789abcdef", lock, *s.db, *s.machines,
                           []
                           {
                               return std::size_t(3);
                           });
            const std::string text = m.count();
            REQUIRE_MESSAGE((Text::contains(text, "updraft_live_agents 3\n") &&
                             !Text::contains(text, "updraft_database_bytes 0\n")),
                            text);
        }
    }

    void updraftctlTagsAndPushesToATag()
    {
        const Api api;
        api.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 4)));
        api.report(telemetry(Store::kOther, "Roomy", Json().set("disk.free_gb", 400)));
        const auto tagged = api.ctl({ "tag", "--where", "disk.free < 10 GB", "--add", "lab" });
        REQUIRE_MESSAGE(tagged.code == 0, tagged.err.c_str());
        UPDRAFT_COMPARE(api.ctl({ "tag", "--machine", Store::kMachine, "--add", "Not Good" }).code, 2);
        UPDRAFT_COMPARE(api.ctl({ "tag", "--machine", Store::kMachine }).code, 2);
        UPDRAFT_COMPARE(api.ctl({ "note", "--machine", Store::kMachine, "--text", "Spare" }).code, 0);
        UPDRAFT_COMPARE(api.get("/admin/machines/" + Store::kMachine)["note"].asString(), std::string("Spare"));
        const auto listed = api.ctl({ "machines", "--tag", "lab" });
        REQUIRE_MESSAGE((Text::contains(listed.out, "Low") && Text::contains(listed.out, "#lab") &&
                         !Text::contains(listed.out, "Roomy")),
                        listed.out.c_str());
        test::TempDir dir;
        const auto nobody = api.ctl(approvedBySomebody(
            dir.path(), { "push", "--action", "check-now", "--tag", "lab" })); // who has the tag is the server's word
        REQUIRE_MESSAGE((nobody.code == 1 && Text::contains(nobody.err, "nobody vouched for this name") &&
                         Text::contains(nobody.err, "not approved")),
                        nobody.err);
        const auto dry = api.ctl(
            approvedBySomebody(dir.path(), { "push", "--action", "check-now", "--tag", "lab", "--dry-run" }), true);
        REQUIRE_MESSAGE(dry.code == 0, dry.err.c_str());
        const std::string payload =
            base::Crypto::fromBase64Up(Json::parse(dry.out).value_or(Json())["payload"].asString(), 65536).value_or("");
        REQUIRE_MESSAGE((Text::contains(payload, Store::kMachine) && !Text::contains(payload, "lab")),
                        payload.c_str()); // names, never the tag
    }

    // Only failed ones, only those that are to be shown, and gone from the answer as soon as they are solved.
    void aMachineHearsWhatItFails()
    {
        for (const std::string& url : Store::urls())
        {
            const Store s(url);
            std::string why;
            const Json rules = *Json::parse(
                R"([{"id":"disk","title":"Room on the\ndisk","fact":"disk.free_gb","op":"ge","value":10,"notice":"Empty the bin."},
                {"id":"quiet","title":"Quiet","fact":"disk.free_gb","op":"ge","value":10},{"id":"dark","title":"Dark","fact":"os.version","op":"eq","value":"9","notice":""}])");
            REQUIRE_MESSAGE(s.machines->setRules(rules, &why), why);
            s.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 4)), 0);
            const auto heard = [&]
            {
                return s.machines->advice(Store::kMachine, s.now);
            };

            UPDRAFT_COMPARE(heard().toJson().dump(),
                            Json::parse(R"([{"title":"Room on the disk","text":"Empty the bin."}])")->dump());
            REQUIRE(FleetAdvice::read(heard().toJson()));
            REQUIRE(s.machines->advice(Store::kOther, s.now).items.empty());
            REQUIRE(ExceptionStore(*s.db).save(
                { "disk", Store::kMachine, "Ordered", "2026-12-24", "alice", "2026-12-21T12:00:00Z" }, &why));
            REQUIRE(heard().items.empty());
            REQUIRE(ExceptionStore(*s.db).takeEnded(s.now + std::chrono::hours(24 * 4)).size() == 1);
            s.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 40)), 0);
            REQUIRE(heard().items.empty());
        }
    }

    void theAnswerToAReportSaysIt()
    {
        const Api api;
        UPDRAFT_COMPARE(
            api.call(
                   "PUT", "/admin/rules",
                   R"({"rules":[{"id":"disk","title":"Disk","fact":"disk.free_gb","op":"ge","value":10,"notice":"Empty the bin."}]})")
                .status,
            200);
        const auto answer = [&](int free)
        {
            const Json entry = telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", free));
            return Json::parse(
                       api.call("POST", "/v1/report",
                                Json().set("machine", Store::kMachine).set("reports", Json::Array{ entry }).dump())
                           .body)
                .value_or(Json());
        };

        UPDRAFT_COMPARE(answer(4)["advice"][0]["text"].asString(), std::string("Empty the bin."));
        REQUIRE((answer(40)["advice"].isArray() && answer(40)["advice"].size() == 0));
    }

    // A machine names its logs and its values itself: it gets so many of them and no more.
    void oneMachineCantFillTheServer()
    {
        for (const std::string& url : Store::urls())
        {
            const Store s(url);

            for (int round = 0; round < 3; ++round)
            {
                Json facts = Json::Object{};

                for (int i = 0; i < 60; ++i)
                {
                    facts.set("made.up." + std::to_string(round * 60 + i), i);
                }

                s.report(Json()
                             .set("type", "telemetry")
                             .set("machine", Store::kMachine)
                             .set("platform", "macos-arm64")
                             .set("agent", "1.0.0")
                             .set("label", "")
                             .set("facts", facts),
                         3 - round);
            }

            UPDRAFT_COMPARE(s.count("SELECT COUNT(DISTINCT metric) FROM telemetry_history"), std::int64_t(100));
            const auto id = [](int i)
            {
                const std::string n = std::to_string(i);
                return std::string(32 - n.size(), '0') + n;
            };

            for (int i = 0; i < 2100; ++i)
            {
                s.output(id(i), 1, "x", 1);
            }

            UPDRAFT_COMPARE(s.count("SELECT COUNT(DISTINCT command) FROM command_output"), std::int64_t(2000));
            s.output(id(5), 2, "more", 1); // those that are there go on
            UPDRAFT_COMPARE(s.count("SELECT COUNT(*) FROM command_output"), std::int64_t(2001));
        }
    }
};

UPDRAFT_CASE(TstFleetCare, oneMachineCantFillTheServer)
UPDRAFT_CASE(TstFleetCare, tagsAreTheServersWordAndAnswerConditions)
UPDRAFT_CASE(TstFleetCare, theApiChangesTagsAndNotesAndRecordsIt)
UPDRAFT_CASE(TstFleetCare, updraftctlTagsAndPushesToATag)
UPDRAFT_CASE(TstFleetCare, anExceptionCountsAsNeitherFailingNorCompliant)
UPDRAFT_CASE(TstFleetCare, exceptionsAreMadeAndEndedThroughTheApi)
UPDRAFT_CASE(TstFleetCare, updraftctlExceptsAMachine)
UPDRAFT_CASE(TstFleetCare, complianceIsCountedByDay)
UPDRAFT_CASE(TstFleetCare, theServerCountsByItself)
UPDRAFT_CASE(TstFleetCare, aForgottenMachineLeavesNothingButItsReports)
UPDRAFT_CASE(TstFleetCare, onlyAnAdminForgetsAndOnlyWhatIsOffline)
UPDRAFT_CASE(TstFleetCare, initWritesAConfigWithEverythingOff)
UPDRAFT_CASE(TstFleetCare, doctorSaysWhyAMachineDoesNotAnswer)
UPDRAFT_CASE(TstFleetCare, onlyOperatorsReadAnApprovedCommand)
UPDRAFT_CASE(TstFleetCare, metricsHoldTotalsAndNothingAboutAMachine)
UPDRAFT_CASE(TstFleetCare, theMetricsTokenIsItsOwn)
UPDRAFT_CASE(TstFleetCare, metricsCountOnEachDatabase)
UPDRAFT_CASE(TstFleetCare, rulesAskForDisksAndTheOwnerTakesThemBack)
UPDRAFT_CASE(TstFleetCare, aSleepingMachineIsMatchedWithOneThatCanWakeIt)
UPDRAFT_CASE(TstFleetCare, updraftctlWakesThroughAnotherMachine)
UPDRAFT_CASE(TstFleetCare, aConditionListsOnlyMachinesItHoldsFor)
UPDRAFT_CASE(TstFleetCare, theApiRepeatsTheConditionAndNamesTheMistake)
UPDRAFT_CASE(TstFleetCare, updraftctlTakesPartOfAnIdOrALabel)
UPDRAFT_CASE(TstFleetCare, updraftctlFindsAndPushesToWhatItFound)
UPDRAFT_CASE(TstFleetCare, aMachineHearsWhatItFails)
UPDRAFT_CASE(TstFleetCare, theAnswerToAReportSaysIt)
UPDRAFT_CASE(TstFleetCare, howTheSystemsSettingsStand)
