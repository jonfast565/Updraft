// Looking after a fleet: finding machines by a condition, on SQLite and (UPDRAFT_TEST_PG_URL) PostgreSQL, through the
// admin API and with updraftctl.
#include "StoreFixture.h"
#include "FleetServer.h"

#include "Fetch.h"
#include "ChildProcess.h"
#include "Files.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/MachineTags.h"
#include "updraft/fleet/RuleLanguage.h"

using namespace updraft;
using base::Json;
using base::Text;
using test::Store;

namespace {

Json telemetry(const std::string &machine, const std::string &label, const Json &facts)
{
    return Json().set("type", "telemetry").set("machine", machine).set("platform", "macos-arm64").set("agent", "1.2.0").set("label", label).set("facts", facts);
}

// A running server with an admin token, and updraftctl to talk to it.
struct Api {
    std::unique_ptr<FleetServer> server;
    std::string base;

    explicit Api(FleetServer::Options o = {})
    {
        o.adminToken = "ADMIN-TOKEN";
        server = std::make_unique<FleetServer>(o);
        std::string err;
        REQUIRE_MESSAGE(server->start(&err), err.c_str());
        base = "http://127.0.0.1:" + std::to_string(server->port());
    }
    test::Fetch::Answer call(const std::string &method, const std::string &path, const std::string &body = {}, const std::string &token = "ADMIN-TOKEN") const
    {
        return test::Fetch::run(method, base + path, token, body);
    }
    Json get(const std::string &path) const { return Json::parse(call("GET", path).body).value_or(Json()); }
    void report(const Json &entry) const
    {
        const auto a = call("POST", "/v1/report", Json().set("reports", Json::Array{entry}).dump());
        REQUIRE_MESSAGE(a.status == 200, a.body.c_str());
    }
    struct Ran { int code = -1; std::string out, err; };
    Ran ctl(std::vector<std::string> args) const
    {
        args.insert(args.begin(), "fleet");
        args.insert(args.end(), {"--server", base, "--token", "ADMIN-TOKEN"});
        test::Process p;
        p.start(UPDRAFTCTL_EXE, args);
        REQUIRE(p.waitForFinished(60000));
        return {p.exitCode(), p.readAllStandardOutput(), p.readAllStandardError()};
    }
};

const std::string kThird = "1234123412341234";

} // namespace

class TstFleetCare {
public:
    // ---- finding by a condition ------------------------------------------------------------------------------------

    void aConditionListsOnlyMachinesItHoldsFor()
    {
        for (const std::string &url : Store::urls()) {
            const Store s(url);
            s.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 4)), 0);
            s.report(telemetry(Store::kOther, "Roomy", Json().set("disk.free_gb", 400)), 0);
            s.report(telemetry(kThird, "Silent", Json().set("cpu.percent", 1)), 0);
            const auto c = fleet::RuleLanguage::parseCondition("disk.free < 10 GB");
            const Json r = s.machines->matching(c.expr, s.now);
            UPDRAFT_COMPARE(r["machines"].size(), std::size_t(1));
            UPDRAFT_COMPARE(r["machines"][0]["id"].asString(), Store::kMachine);
            REQUIRE(Text::contains(r["machines"][0]["evidence"].asString(), "disk.free_gb = 4"));
            UPDRAFT_COMPARE(r["undetermined"].asInt(), std::int64_t(1));   // never listed as a match
            // the negation does not list it either: not known is not "no"
            const Json n = s.machines->matching(fleet::RuleLanguage::parseCondition("not disk.free < 10 GB").expr, s.now);
            UPDRAFT_COMPARE(n["machines"].size(), std::size_t(1));
            UPDRAFT_COMPARE(n["machines"][0]["id"].asString(), Store::kOther);
        }
    }

    void theApiRepeatsTheConditionAndNamesTheMistake()
    {
        const Api api;
        api.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 4)));
        api.report(telemetry(Store::kOther, "Roomy", Json().set("disk.free_gb", 400)));
        const auto ask = [&](const std::string &where) { return api.call("GET", "/admin/machines?where=" + base::Url::percentEncode(where)); };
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
        UPDRAFT_COMPARE(ask("").status, 400);                          // asked for, and empty: not "everybody"
        UPDRAFT_COMPARE(api.get("/admin/machines")["machines"].size(), std::size_t(2));
        REQUIRE(!api.get("/admin/machines").contains("where"));
        UPDRAFT_COMPARE(api.call("GET", "/admin/machines?where=x", {}, "WRONG").status, 401);
    }

    void updraftctlFindsAndPushesToWhatItFound()
    {
        const Api api;
        api.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 4)));
        api.report(telemetry(Store::kOther, "Roomy", Json().set("disk.free_gb", 400)));
        const auto listed = api.ctl({"machines", "--where", "disk.free < 10 GB"});
        UPDRAFT_COMPARE(listed.code, 0);
        REQUIRE_MESSAGE((Text::contains(listed.out, "Low") && !Text::contains(listed.out, "Roomy")), listed.out.c_str());
        REQUIRE(Text::contains(listed.err, "1 machine matches"));
        const auto bad = api.ctl({"machines", "--where", "disk.free <"});
        UPDRAFT_COMPARE(bad.code, 1);
        REQUIRE_MESSAGE(Text::contains(bad.err, "column "), bad.err.c_str());

        test::TempDir dir;
        const std::string key = dir.filePath("key");
        {
            test::File f(key);
            REQUIRE(f.open(test::File::WriteOnly));
            f.write(base::Crypto::toBase64(base::Crypto::generateKeyPair().secretKey));
        }
        const std::vector<std::string> push{"push", "--key", key, "--action", "check-now", "--where"};
        const auto with = [&](std::initializer_list<std::string> more) { auto a = push; a.insert(a.end(), more); return api.ctl(a); };
        const auto none = with({"disk.free < 1 GB"});
        UPDRAFT_COMPARE(none.code, 1);
        REQUIRE_MESSAGE(Text::contains(none.err, "nothing was signed or sent"), none.err.c_str());
        UPDRAFT_COMPARE(with({"disk.free < 10 GB", "--all"}).code, 2);
        UPDRAFT_COMPARE(api.get("/admin/commands")["commands"].size(), std::size_t(0));
        const auto sent = with({"disk.free < 10 GB"});
        REQUIRE_MESSAGE(sent.code == 0, sent.err.c_str());
        REQUIRE_MESSAGE(Text::contains(sent.err, Store::kMachine + "  Low"), sent.err.c_str());   // said before it is signed
        const Json c = api.get("/admin/commands")["commands"][0];
        REQUIRE_MESSAGE((Text::contains(c.dump(), Store::kMachine) && !Text::contains(c.dump(), Store::kOther)), c.dump().c_str());
    }

    // ---- tags and notes --------------------------------------------------------------------------------------------

    void tagsAreTheServersWordAndAnswerConditions()
    {
        for (const std::string &url : Store::urls()) {
            const Store s(url);
            // a machine that claims a tag does not get it
            s.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 4).set("tag.lab.set", true).set("tag.vip.set", 1)), 0);
            s.report(telemetry(Store::kOther, "Roomy", Json().set("disk.free_gb", 400)), 0);
            const auto matching = [&](const std::string &where) {
                const auto c = fleet::RuleLanguage::parseCondition(where);
                REQUIRE_MESSAGE(c.ok(), c.problem().c_str());
                const Json r = s.machines->matching(c.expr, s.now);
                UPDRAFT_COMPARE(r["undetermined"].asInt(), std::int64_t(0));   // the server knows every tag: no is no
                std::vector<std::string> ids;
                for (const Json &m : r["machines"].array()) ids.push_back(m["id"].asString());
                return ids;
            };
            using Ids = std::vector<std::string>;
            UPDRAFT_COMPARE(matching("tag.lab.set == true"), Ids{});
            UPDRAFT_COMPARE(s.count("SELECT COUNT(*) FROM telemetry_history WHERE metric LIKE 'tag.%'"), std::int64_t(0));
            const MachineAbout about(*s.db);
            std::string why;
            const auto change = [&](const std::string &body) { const auto c = MachineAbout::Change::parse(*Json::parse(body), &why); REQUIRE_MESSAGE(c, why.c_str()); return *c; };
            REQUIRE_MESSAGE(about.change({Store::kMachine, Store::kOther}, change(R"({"add":["lab","vip"]})"), "alex", s.now, &why), why.c_str());
            REQUIRE(about.change({Store::kOther}, change(R"({"remove":["lab"],"add":["old"]})"), "sam", s.now, &why));
            UPDRAFT_COMPARE(matching("tag.lab.set == true"), Ids{Store::kMachine});
            UPDRAFT_COMPARE(matching("not tag.lab.set == true"), Ids{Store::kOther});
            UPDRAFT_COMPARE(matching("tag.lab.set != true"), Ids{Store::kOther});
            UPDRAFT_COMPARE(matching("tag.lab.set exists"), Ids{Store::kMachine});
            UPDRAFT_COMPARE(matching("tag.lab.set missing"), Ids{Store::kOther});
            UPDRAFT_COMPARE(matching(fleet::MachineTags::condition({"lab", "old"})).size(), std::size_t(2));
            const Json m = s.machines->machine(Store::kOther, s.now);
            UPDRAFT_COMPARE(m["tags"].dump(), std::string(R"(["old","vip"])"));
            UPDRAFT_COMPARE(m["about_by"].asString(), std::string("sam"));

            // one that would have too many tags stops all of it
            std::string many = R"({"add":["t0")";
            for (int i = 1; i < 20; ++i) many += ",\"t" + std::to_string(i) + "\"";
            REQUIRE(!about.change({Store::kOther, Store::kMachine}, change(many + "]}"), "alex", s.now, &why));
            REQUIRE(Text::contains(why, "at most 20"));
            UPDRAFT_COMPARE(s.machines->machine(Store::kOther, s.now)["tags"].size(), std::size_t(2));
            // nothing left to say: nothing is kept
            REQUIRE(about.change({Store::kOther}, change(R"({"tags":[]})"), "alex", s.now, &why));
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
        UPDRAFT_COMPARE(api.call("PUT", about, R"({"tags":["lab"],"note":"Under the desk.\nAsk SECRET-NAME"})").status, 200);
        const Json m = api.get("/admin/machines/" + Store::kMachine);
        UPDRAFT_COMPARE(m["note"].asString(), std::string("Under the desk.\nAsk SECRET-NAME"));
        UPDRAFT_COMPARE(m["about_by"].asString(), std::string("shared admin token"));
        UPDRAFT_COMPARE(api.call("PUT", about, R"({"note":""})").status, 200);        // the tags stay
        UPDRAFT_COMPARE(api.get("/admin/machines/" + Store::kMachine)["tags"].size(), std::size_t(1));

        const std::string longTag(41, 'a'), longNote(501, 'n');
        for (const std::string &bad : {std::string("[]"), std::string("{}"), std::string(R"({"tags":"lab"})"), std::string(R"({"tags":["Lab"]})"), std::string(R"({"tags":["a b"]})"),
                                       std::string(R"({"tags":["a","a"]})"), "{\"tags\":[\"" + longTag + "\"]}", "{\"note\":\"" + longNote + "\"}", std::string(R"({"note":"\u0007"})"),
                                       std::string(R"({"tags":["a"],"add":["b"]})")})
            REQUIRE_MESSAGE(api.call("PUT", about, bad).status == 400, bad.c_str());
        UPDRAFT_COMPARE(api.call("PUT", "/admin/machines/aaaaaaaaaaaaaaaa/about", R"({"tags":["lab"]})").status, 404);
        // several: all or none
        UPDRAFT_COMPARE(api.call("POST", "/admin/tags", R"({"machines":[")" + Store::kOther + R"(","aaaaaaaaaaaaaaaa"],"add":["x"]})").status, 404);
        REQUIRE(!api.get("/admin/machines/" + Store::kOther).contains("tags"));
        UPDRAFT_COMPARE(api.call("POST", "/admin/tags", R"({"machines":[],"add":["x"]})").status, 400);
        UPDRAFT_COMPARE(api.call("POST", "/admin/tags", R"({"machines":[")" + Store::kOther + R"("],"note":"x"})").status, 400);

        const auto audit = api.call("GET", "/admin/audit?after=0&limit=500").body;
        REQUIRE(Text::contains(audit, "tags-changed"));
        REQUIRE_MESSAGE(!Text::contains(audit, "SECRET-NAME"), audit.c_str());   // what a note says is not repeated in the record
    }

    void updraftctlTagsAndPushesToATag()
    {
        const Api api;
        api.report(telemetry(Store::kMachine, "Low", Json().set("disk.free_gb", 4)));
        api.report(telemetry(Store::kOther, "Roomy", Json().set("disk.free_gb", 400)));
        const auto tagged = api.ctl({"tag", "--where", "disk.free < 10 GB", "--add", "lab"});
        REQUIRE_MESSAGE(tagged.code == 0, tagged.err.c_str());
        UPDRAFT_COMPARE(api.ctl({"tag", "--machine", Store::kMachine, "--add", "Not Good"}).code, 2);
        UPDRAFT_COMPARE(api.ctl({"tag", "--machine", Store::kMachine}).code, 2);
        UPDRAFT_COMPARE(api.ctl({"note", "--machine", Store::kMachine, "--text", "Spare"}).code, 0);
        UPDRAFT_COMPARE(api.get("/admin/machines/" + Store::kMachine)["note"].asString(), std::string("Spare"));
        const auto listed = api.ctl({"machines", "--tag", "lab"});
        REQUIRE_MESSAGE((Text::contains(listed.out, "Low") && Text::contains(listed.out, "#lab") && !Text::contains(listed.out, "Roomy")), listed.out.c_str());
        test::TempDir dir;
        const std::string key = dir.filePath("key");
        REQUIRE(base::Fs::writeFileAtomic(key, base::Crypto::toBase64(base::Crypto::generateKeyPair().secretKey)));
        const auto dry = api.ctl({"push", "--key", key, "--action", "check-now", "--tag", "lab", "--dry-run"});
        REQUIRE_MESSAGE(dry.code == 0, dry.err.c_str());
        const std::string payload = base::Crypto::fromBase64Up(Json::parse(dry.out).value_or(Json())["payload"].asString(), 65536).value_or("");
        REQUIRE_MESSAGE((Text::contains(payload, Store::kMachine) && !Text::contains(payload, "lab")), payload.c_str());   // names, never the tag
    }
};

UPDRAFT_CASE(TstFleetCare, tagsAreTheServersWordAndAnswerConditions)
UPDRAFT_CASE(TstFleetCare, theApiChangesTagsAndNotesAndRecordsIt)
UPDRAFT_CASE(TstFleetCare, updraftctlTagsAndPushesToATag)
UPDRAFT_CASE(TstFleetCare, aConditionListsOnlyMachinesItHoldsFor)
UPDRAFT_CASE(TstFleetCare, theApiRepeatsTheConditionAndNamesTheMistake)
UPDRAFT_CASE(TstFleetCare, updraftctlFindsAndPushesToWhatItFound)
