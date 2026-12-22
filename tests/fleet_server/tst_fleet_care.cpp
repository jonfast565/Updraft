// Looking after a fleet: finding machines by a condition, on SQLite and (UPDRAFT_TEST_PG_URL) PostgreSQL, through the
// admin API and with updraftctl.
#include "StoreFixture.h"
#include "FleetServer.h"

#include "Fetch.h"
#include "ChildProcess.h"
#include "Files.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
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
};

UPDRAFT_CASE(TstFleetCare, aConditionListsOnlyMachinesItHoldsFor)
UPDRAFT_CASE(TstFleetCare, theApiRepeatsTheConditionAndNamesTheMistake)
UPDRAFT_CASE(TstFleetCare, updraftctlFindsAndPushesToWhatItFound)
