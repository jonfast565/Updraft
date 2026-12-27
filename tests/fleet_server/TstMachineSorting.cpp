// What machines are sorted by: categories with fixed values, smart groups, and what follows from them for a machine.
#include "../../apps/updraft-fleet-server/MachineSorting.h"
#include "ApprovalBench.h"
#include "support/Process.h"
#include "support/TestUtil.h"
#include "updraft/agent/AgentConfig.h"
#include "updraft/base/Process.h"
#include "updraft/fleet/MachineCategories.h"
#include "updraft/fleet/SmartGroups.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/SettingsFile.h"

using namespace updraft;
using accounts::Role;
using base::Json;
using base::Text;
using base::Time;
using fleet::MachineCategories;
using fleet::SmartGroups;
using test::AccountsServer;

class TstMachineSorting
{
    static inline const std::string kBerlin = std::string(32, '1');
    static inline const std::string kKiosk = std::string(32, '2');

    static Json json(const std::string& text)
    {
        std::string why;
        const auto j = Json::parse(text, &why);
        REQUIRE_MESSAGE(j, (why + text));
        return *j;
    }

    static constexpr const char* kRoles =
        R"([{"id":"role","name":"Role","values":[{"id":"kiosk","name":"Kiosk"},{"id":"desk","name":"Desk"}]},{"id":"site","name":"Site","values":[{"id":"kiosk","name":"The kiosk"}]}])";

    struct Bench : test::ApprovalBench
    {
        explicit Bench(bool serverApproves = true)
        {
            if (serverApproves)
            {
                admit();
            }

            for (const auto& m : { kBerlin, kKiosk })
            {
                report(m);
            }
        }

        Json report(const std::string& machine, const Json& seen = Json::Object{})
        {
            const Json state = Json()
                                   .set("type", "telemetry")
                                   .set("machine", machine)
                                   .set("platform", "macos-arm64")
                                   .set("agent", "1.2.0")
                                   .set("label", "")
                                   .set("facts", Json().set("disk.free_gb", 5.0));
            return test::TestMachines::report(s->server(), machine,
                                              Json()
                                                  .set("reports", Json::Array{ state })
                                                  .set("machine", machine)
                                                  .set("host_groups", Json::Array{})
                                                  .set("settings_seen", seen))["settings"];
        }

        std::string settings(const std::string& machine)
        {
            const Json all = report(machine);
            std::string why;
            const auto f = SettingsFile::open(all[0]["file"].asString(), all[0]["signature"].asString(), now(), machine,
                                              Time::now(), &why);
            REQUIRE_MESSAGE(f, why);
            return f->settings.dump();
        }

        AccountsServer::Answer get(const std::string& path, const std::string& who = {})
        {
            return s->call("GET", path, who.empty() ? admin : who);
        }

        AccountsServer::Answer put(const std::string& path, const char* name, const Json& list,
                                   const std::string& who = {})
        {
            return s->call("PUT", path, who.empty() ? admin : who,
                           Json().set(name, list).set("revision", get(path).body["revision"]));
        }

        AccountsServer::Answer categories(const std::string& list, const std::string& who = {})
        {
            return put("/admin/machine-categories", "categories", json(list), who);
        }

        AccountsServer::Answer values(const std::vector<std::string>& machines, const std::string& set,
                                      const std::string& who = {})
        {
            return s->call(
                "POST", "/admin/machine-categories/values", who.empty() ? admin : who,
                Json().set("machines", Json(Json::Array(machines.begin(), machines.end()))).set("set", json(set)));
        }

        AccountsServer::Answer tags(const std::string& machine, const std::string& body, const std::string& who = {})
        {
            return s->call("PUT", "/admin/machines/" + machine + "/about", who.empty() ? admin : who, json(body));
        }

        std::string tagsOf(const std::string& machine)
        {
            return get("/admin/machines/" + machine).body["machine"]["tags"].isNull()
                       ? get("/admin/machines/" + machine).body["tags"].dump()
                       : get("/admin/machines/" + machine).body["machine"]["tags"].dump();
        }
    };

public:
    void categoriesAreReadStrictly()
    {
        std::string why;
        const auto good = MachineCategories::parse(json(kRoles), &why);
        REQUIRE_MESSAGE(good, why);
        UPDRAFT_COMPARE(good->toJson().dump(), json(kRoles).dump());
        UPDRAFT_COMPARE(good->label("role.kiosk"), std::string("Role: Kiosk"));
        UPDRAFT_COMPARE(good->label("role.other"), std::string("role.other"));
        REQUIRE((good->owner("role.other") && !good->value("role.other") && !good->owner("role") &&
                 !good->owner("rolex.kiosk")));
        UPDRAFT_COMPARE(good->problem({ "role.kiosk", "site.kiosk", "x" }), std::string());
        REQUIRE(Text::contains(good->problem({ "role.kiosk", "role.desk" }), "one value of Role"));
        REQUIRE(good->valuesIn({ "x", "site.kiosk", "role.desk", "role.other" }) ==
                std::vector<std::string>{ "role.desk", "site.kiosk" });
        UPDRAFT_COMPARE(MachineCategories::idFor("  Front Desk (2nd) "), std::string("front-desk-2nd"));
        UPDRAFT_COMPARE(MachineCategories::starting().all().size(), std::size_t(4));

        const std::string v40(40, 'v');
        for (const std::string& bad :
             {
                 std::string("{}"), std::string(R"([{"id":"role","name":"Role"}])"),
                 std::string(R"([{"id":"ro.le","name":"Role","values":[]}])"),
                 std::string(R"([{"id":"Role","name":"Role","values":[]}])"),
                 std::string(R"([{"id":"role","name":" ","values":[]}])"),
                 std::string(R"([{"id":"role","name":"a\nb","values":[]}])"),
                 std::string(R"([{"id":"role","name":"Role","values":[],"more":1}])"),
                 std::string(R"([{"id":"a","name":"Role","values":[]},{"id":"b","name":"role","values":[]}])"),
                 std::string(R"([{"id":"a","name":"A","values":[{"id":"x","name":"X"},{"id":"x","name":"Y"}]}])"),
                 R"([{"id":"role","name":"Role","values":[{"id":")" + v40 + R"(","name":"V"}]}])"
             })
        {
            REQUIRE_MESSAGE(!MachineCategories::parse(json(bad), &why), bad);
        }
    }

    void smartGroupsAreReadStrictly()
    {
        std::string why;
        const char* full = R"([{"id":"full","name":"Low on space","where":"disk.free < 10 GB"}])";
        const auto good = SmartGroups::parse(json(full), &why);
        REQUIRE_MESSAGE(good, why);
        UPDRAFT_COMPARE(good->toJson().dump(), json(full).dump());
        REQUIRE((good->find("full") && !good->find("empty")));

        for (
            const char* bad :
            {
                "{}", R"([{"id":"full","name":"Low"}])", R"([{"id":"full","name":"Low","where":"disk.free <"}])",
                R"([{"id":"full","name":"Low","where":""}])",
                R"([{"id":"a b","name":"Low","where":"disk.free < 10 GB"}])",
                R"([{"id":"a","name":"Low","where":"disk.free < 1 GB"},{"id":"a","name":"Two","where":"disk.free < 1 GB"}])"
            })
        {
            REQUIRE_MESSAGE(!SmartGroups::parse(json(bad), &why), bad);
        }
    }

    void aMachineHasOneValueOfEach()
    {
        Bench b;
        UPDRAFT_COMPARE(b.get("/admin/machine-categories").body["categories"].size(), std::size_t(4)); // to begin with
        REQUIRE_MESSAGE(b.categories(kRoles).status == 200, "categories");
        REQUIRE(b.tags(kKiosk, R"({"tags":["lab"]})").status == 200);
        REQUIRE(b.values({ kBerlin, kKiosk }, R"({"role":"kiosk"})").status == 200);
        REQUIRE(b.values({ kKiosk }, R"({"role":"desk","site":"kiosk"})").status == 200);
        UPDRAFT_COMPARE(b.tagsOf(kKiosk), std::string(R"(["lab","role.desk","site.kiosk"])"));
        UPDRAFT_COMPARE(b.tagsOf(kBerlin), std::string(R"(["role.kiosk"])"));
        UPDRAFT_COMPARE(b.get("/admin/machine-categories").body["machines"].dump(),
                        std::string(R"({"role.desk":1,"role.kiosk":1,"site.kiosk":1})"));
        // conditions find them like any tag
        const auto found = b.get("/admin/machines?where=tag.role.desk.set%20%3D%3D%20true");
        REQUIRE_MESSAGE((found.body["machines"].size() == 1 && found.body["machines"][0]["id"].asString() == kKiosk),
                        found.text);
        REQUIRE(b.values({ kKiosk }, R"({"role":null})").status == 200);
        UPDRAFT_COMPARE(b.tagsOf(kKiosk), std::string(R"(["lab","site.kiosk"])"));

        for (const char* bad : { R"({"role":"other"})", R"({"color":"red"})", R"({"role":7})", "{}" })
        {
            UPDRAFT_COMPARE(b.values({ kKiosk }, bad).status, 400);
        }

        UPDRAFT_COMPARE(b.values({ kKiosk, std::string(32, '9') }, R"({"role":"desk"})").status, 404);
        UPDRAFT_COMPARE(b.values({}, R"({"role":"desk"})").status, 400);
        REQUIRE(b.recorded("machine-categories-set", "desk"));
    }

    // A tag can't be used to go around who may set a category, nor to end up with two values.
    void tagsLeaveCategoriesAlone()
    {
        Bench b;
        REQUIRE(b.tags(kKiosk, R"({"tags":["role.test","x"]})").status == 200); // looks like a value, and is only a tag
        REQUIRE(b.categories(kRoles).status == 200);
        UPDRAFT_COMPARE(b.get("/admin/machine-categories").body["loose"].dump(), std::string(R"({"role.test":1})"));
        REQUIRE(b.values({ kKiosk }, R"({"role":"desk"})").status == 200);

        for (const char* bad :
             {
                 R"({"add":["role.kiosk"]})", R"({"add":["role.new"]})", R"({"remove":["role.desk"]})",
                 R"({"tags":["x"]})", R"({"tags":["role.kiosk"]})", R"({"tags":["role.desk","role.kiosk"]})"
             })
        {
            const auto a = b.tags(kKiosk, bad);
            REQUIRE_MESSAGE(a.status == 400, (bad + a.text));
        }

        REQUIRE(b.tags(kKiosk, R"({"remove":["role.test"],"add":["y"]})").status == 200);
        REQUIRE(b.tags(kKiosk, R"({"tags":["role.desk","z"]})").status == 200);
        UPDRAFT_COMPARE(b.tagsOf(kKiosk), std::string(R"(["role.desk","z"])"));
    }

    void changingTheListLosesNothing()
    {
        Bench b;
        REQUIRE(b.tags(kKiosk, R"({"tags":["role.a","role.b"]})").status == 200);
        const auto two =
            b.categories(R"([{"id":"role","name":"Role","values":[{"id":"a","name":"A"},{"id":"b","name":"B"}]}])");
        REQUIRE_MESSAGE((two.status == 409 && Text::contains(two.text, "1 machine has more than one")), two.text);
        REQUIRE(b.categories(R"([{"id":"role","name":"Role","values":[{"id":"a","name":"A"}]}])").status ==
                200); // the tag is a value now
        const auto used = b.categories("[]");
        REQUIRE_MESSAGE((used.status == 409 && Text::contains(used.text, "1 machine has \\\"Role: A\\\"")), used.text);
        // somebody else's change is not lost
        const auto stale = b.s->call("PUT", "/admin/machine-categories", b.admin,
                                     Json().set("categories", json(kRoles)).set("revision", "0123456789abcdef"));
        REQUIRE((stale.status == 409));
        REQUIRE(b.values({ kKiosk }, R"({"role":null})").status == 200);
        REQUIRE(b.s->call("PUT", "/admin/machine-settings", b.admin,
                          json(R"({"scope":"category","name":"role.a","set":{"keep_packages":3}})"))
                    .status == 200);
        const auto set = b.categories("[]");
        REQUIRE_MESSAGE((set.status == 409 && Text::contains(set.text, "settings")), set.text);
        REQUIRE(b.s->call("PUT", "/admin/machine-settings", b.admin,
                          json(R"({"scope":"category","name":"role.a","set":{"keep_packages":null}})"))
                    .status == 200);
        REQUIRE(b.categories("[]").status == 200);
        UPDRAFT_COMPARE(b.get("/admin/machine-categories").body["categories"].size(),
                        std::size_t(0)); // none, not the ones to begin with
    }

    // Forgetting takes its tags along, so with a value of a category that is a change of what the server signs for it.
    void forgettingASortedMachine()
    {
        Bench b;
        REQUIRE((b.categories(kRoles).status == 200 && b.values({ kKiosk }, R"({"role":"desk"})").status == 200));
        const auto ageTelemetry = [&]
        {
            REQUIRE(b.s->server().accounts().store().db().execute(
                "UPDATE machine_telemetry SET received = ?", { Time::toIso(Time::now() - std::chrono::days(30)) }));
        };

        b.s->server().exclusively(ageTelemetry);
        b.s->add("adam", Role::Admin);
        const std::string adam = b.s->token("adam");
        const auto refused = b.s->call("DELETE", "/admin/machines/" + kKiosk, adam);
        REQUIRE_MESSAGE((refused.status == 403 && refused.body["set_up"].asBool()), refused.text);
        UPDRAFT_COMPARE(b.s->call("DELETE", "/admin/machines/" + kBerlin, adam).status, 200); // that one has none
        UPDRAFT_COMPARE(b.s->call("DELETE", "/admin/machines/" + kKiosk, b.admin).status, 200);
    }

    // The server signs what follows from a category, so whoever sets one has proven twice who they are.
    void whoMaySortWhat()
    {
        Bench b;
        REQUIRE(b.categories(kRoles).status == 200);
        b.s->add("olga", Role::Operator);
        b.s->add("vera", Role::Viewer);
        b.s->add("adam", Role::Admin);
        const std::string olga = b.s->token("olga");
        const std::string vera = b.s->token("vera");
        const std::string adam = b.s->token("adam");
        const std::string shared = b.s->options().adminToken;
        UPDRAFT_COMPARE(b.put("/admin/smart-groups", "groups", json("[]"), adam).status,
                        200); // an admin, with a password alone

        for (const std::string& who : { olga, vera, shared })
        {
            UPDRAFT_COMPARE(b.get("/admin/machine-categories", who).status, 200);
            UPDRAFT_COMPARE(b.categories("[]", who).status, 403);
            UPDRAFT_COMPARE(b.values({ kKiosk }, R"({"role":"desk"})", who).status, 403);
        }

        const std::string group = R"([{"id":"full","name":"Low on space","where":"disk.free < 10 GB"}])";
        UPDRAFT_COMPARE(b.put("/admin/smart-groups", "groups", json(group), vera).status, 403);
        UPDRAFT_COMPARE(b.put("/admin/smart-groups", "groups", json(group), olga).status, 200);
        UPDRAFT_COMPARE(
            b.put("/admin/smart-groups", "groups", json(R"([{"id":"full","name":"x","where":"disk.free <"}])"), olga)
                .status,
            400);
        UPDRAFT_COMPARE(b.get("/admin/smart-groups", vera).body["groups"].dump(), json(group).dump());
        UPDRAFT_COMPARE(
            b.s->call("PUT", "/admin/smart-groups", olga, Json().set("groups", Json::Array{}).set("revision", "x"))
                .status,
            409);
    }

    void settingsFollowTheCategory()
    {
        Bench b;
        REQUIRE(b.categories(kRoles).status == 200);
        const auto set = [&](const std::string& body)
        {
            return b.s->call("PUT", "/admin/machine-settings", b.admin, json(body));
        };

        REQUIRE(set(R"({"scope":"fleet","name":"","set":{"keep_packages":2,"check_interval_minutes":60}})").status ==
                200);
        REQUIRE(set(R"({"scope":"category","name":"site.kiosk","set":{"keep_packages":4}})").status == 200);
        REQUIRE(set(R"({"scope":"category","name":"role.kiosk","set":{"keep_packages":3,"check_interval_minutes":30}})")
                    .status == 200);
        UPDRAFT_COMPARE(b.settings(kBerlin), std::string(R"({"check_interval_minutes":60,"keep_packages":2})"));
        REQUIRE(b.values({ kKiosk }, R"({"role":"kiosk"})").status == 200);
        UPDRAFT_COMPARE(b.settings(kKiosk),
                        std::string(R"({"categories":["role.kiosk"],"check_interval_minutes":30,"keep_packages":3})"));
        REQUIRE(b.values({ kKiosk }, R"({"site":"kiosk"})").status == 200); // the later category wins
        UPDRAFT_COMPARE(
            b.settings(kKiosk),
            std::string(R"({"categories":["role.kiosk","site.kiosk"],"check_interval_minutes":30,"keep_packages":4})"));
        REQUIRE(set("{\"scope\":\"machine\",\"name\":\"" + kKiosk + "\",\"set\":{\"keep_packages\":9}}").status == 200);
        REQUIRE(Text::contains(b.settings(kKiosk), "\"keep_packages\":9"));
        const Json about = b.get("/admin/machine-settings/machines/" + kKiosk).body["settings"];
        UPDRAFT_COMPARE(about["check_interval_minutes"]["from"].asString(), std::string("category role.kiosk"));
        REQUIRE(b.values({ kKiosk }, R"({"role":null,"site":null})").status == 200);
        UPDRAFT_COMPARE(b.settings(kKiosk), std::string(R"({"check_interval_minutes":60,"keep_packages":9})"));
        // not by hand, and not for a value that isn't there
        UPDRAFT_COMPARE(set(R"({"scope":"fleet","name":"","set":{"categories":["role.kiosk"]}})").status, 400);
        UPDRAFT_COMPARE(set(R"({"scope":"category","name":"role.other","set":{"keep_packages":3}})").status, 400);
        UPDRAFT_COMPARE(set(R"({"scope":"category","name":"role.kiosk","set":{"host_groups":["x"]}})").status, 400);
    }

    void softwareIsForACategory()
    {
        std::string why;
        const auto c = agent::AgentConfig::fromJson(
            Json()
                .set("host_groups", Json::Array{ "lab" })
                .set("categories", Json::Array{ "role.kiosk" })
                .set("source", Json().set("kind", "https").set("url", "https://u.example/"))
                .set("root_certificate", base::Crypto::toBase64(test::TestFleet().root.front().der()))
                .set("products", Json::Array{})
                .dump(),
            &why);
        REQUIRE_MESSAGE(c, why);
        Catalog::Package p;
        p.audience = { "role.kiosk" };
        REQUIRE(p.isFor(c->audiences()));
        p.audience = { "role.desk", "lab" };
        REQUIRE(p.isFor(c->audiences()));
        p.audience = { "role.desk" };
        REQUIRE(!p.isFor(c->audiences()));
    }

    void fromTheCommandLine()
    {
        Bench b;
        std::string said;
        const auto run = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(), "fleet");
            args.insert(args.end(), { "--server", b.s->base(), "--token-file", ::updraft::test::tokenFile(b.admin) });
            test::Process p;
            p.setProcessChannelMode(test::Process::MergedChannels);
            p.start(UPDRAFTCTL_EXE, args);
            REQUIRE(p.waitForFinished(60000));
            said = p.readAll();
            return p.exitCode();
        };

        REQUIRE_MESSAGE(run({ "category", "save", "role.kiosk", "--name", "Kiosk" }) == 0, said);
        REQUIRE_MESSAGE(run({ "category", "save", "floor", "--name", "Floor" }) == 0, said);
        REQUIRE_MESSAGE(run({ "category", "set", "role.kiosk", "--where", "disk.free < 10 GB" }) == 0, said);
        REQUIRE_MESSAGE(Text::contains(said, "2 machines"), said);
        REQUIRE_MESSAGE(run({ "category", "unset", "role", "--machine", kBerlin }) == 0, said);
        REQUIRE_MESSAGE(run({ "category" }) == 0, said);
        REQUIRE_MESSAGE(
            (Text::contains(said, "role.kiosk   Kiosk   1") && Text::contains(said, "Floor   (no values yet)")), said);
        UPDRAFT_COMPARE(run({ "category", "remove", "role.kiosk" }), 1);
        REQUIRE_MESSAGE(Text::contains(said, "1 machine has"), said);
        UPDRAFT_COMPARE(run({ "category", "remove", "role.none" }), 1);
        UPDRAFT_COMPARE(run({ "category", "save", "color.red", "--name", "Red" }), 1);
        UPDRAFT_COMPARE(run({ "category", "set", "role" }), 2);
        REQUIRE_MESSAGE(run({ "category", "remove", "floor" }) == 0, said);
        REQUIRE_MESSAGE(run({ "settings", "set", "--category", "role.kiosk", "keep_packages=7" }) == 0, said);
        REQUIRE(
            (run({ "settings", kKiosk }) == 0 && Text::contains(said, "keep_packages = 7   from category role.kiosk")));
        REQUIRE_MESSAGE(
            run({ "smart-group", "save", "full", "--name", "Low on space", "--where", "disk.free < 10 GB" }) == 0,
            said);
        REQUIRE((run({ "smart-group" }) == 0 && Text::contains(said, "full   Low on space   disk.free < 10 GB")));
        UPDRAFT_COMPARE(run({ "smart-group", "save", "bad", "--name", "Bad", "--where", "disk.free <" }), 2);
        UPDRAFT_COMPARE(run({ "smart-group", "save", "new", "--name", "New" }), 1);
        REQUIRE((run({ "smart-group", "remove", "full" }) == 0 && run({ "smart-group" }) == 0 &&
                 Text::contains(said, "no smart groups")));
    }
};

UPDRAFT_CASE(TstMachineSorting, categoriesAreReadStrictly)
UPDRAFT_CASE(TstMachineSorting, smartGroupsAreReadStrictly)
UPDRAFT_CASE(TstMachineSorting, aMachineHasOneValueOfEach)
UPDRAFT_CASE(TstMachineSorting, tagsLeaveCategoriesAlone)
UPDRAFT_CASE(TstMachineSorting, changingTheListLosesNothing)
UPDRAFT_CASE(TstMachineSorting, forgettingASortedMachine)
UPDRAFT_CASE(TstMachineSorting, whoMaySortWhat)
UPDRAFT_CASE(TstMachineSorting, settingsFollowTheCategory)
UPDRAFT_CASE(TstMachineSorting, softwareIsForACategory)
UPDRAFT_CASE(TstMachineSorting, fromTheCommandLine)
