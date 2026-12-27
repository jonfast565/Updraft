// Which software is put on which machines: who may say so, whom it reaches, what stops it from reaching too many, and
// what machines are told.
#include "ApprovalBench.h"
#include "Says.h"
#include "support/Process.h"
#include "support/TestCatalogue.h"
#include "support/TestUtil.h"
#include "updraft/base/Process.h"
#include "updraft/fleet/MachineSelector.h"
#include "updraft/keys/MachineDesk.h"
#include "updraft/model/SettingsFile.h"

using namespace updraft;
using accounts::Role;
using base::Fs;
using base::Json;
using base::Text;
using base::Time;
using fleet::MachineSelector;
using fleet::Verdict;
using test::AccountsServer;
using test::TestCatalogue;
using test::TestMachines;

class TstAssignments
{
    static Json json(const std::string& text)
    {
        std::string why;
        const auto j = Json::parse(text, &why);
        REQUIRE_MESSAGE(j, (why + text));
        return *j;
    }

    static std::string id(int n)
    {
        std::string s = std::to_string(n);
        return std::string(32 - s.size(), 'a') + s;
    }

    struct Bench : test::ApprovalBench
    {
        TestCatalogue software;
        std::string gina = fleet.person("gina", { "grant" });
        std::string publisher = fleet.service("pub", { "software", "policy" });
        base::TimePoint clock = Time::now();

        explicit Bench(bool serverApproves = true)
        {
            if (serverApproves)
            {
                admit();
            }

            publishFleet();

            for (const char* p : { "fix", "tool", "other" })
            {
                software.offer(p, TestCatalogue::release("acme/" + std::string(p)), gina, fleet.start);
            }

            software.catalog.collections.push_back({ "kit", "The kit", "", { "fix", "tool" } });
            publish();
            s->add("olga", Role::Operator);
            s->add("vera", Role::Viewer);
            s->add("adam", Role::Admin);
        }

        void publish()
        {
            const auto [text, sig] = software.next(publisher, fleet.start);
            REQUIRE((Fs::writeFileAtomic(updates + "/catalog.json", text) &&
                     Fs::writeFileAtomic(updates + "/catalog.json.sig", sig)));
        }

        std::map<std::string, Json> kept; // machine -> what it was told last
        std::map<std::string, std::int64_t> serials;

        Json report(const std::string& machine, const Says& says = {})
        {
            Json reports = Json::Array{};
            Json packages = Json::Array{};

            for (const std::string& p : says.has)
            {
                packages.push(Json().set("id", p).set("kind", "release").set("version", "1").set("by", "fleet"));
            }

            reports.push(
                Json()
                    .set("type", "telemetry")
                    .set("machine", machine)
                    .set("platform", "macos-arm64")
                    .set("agent", "1.2.0")
                    .set("label", "")
                    .set("facts", says.free < 0 ? Json().set("cpu.count", 4) : Json().set("disk.free_gb", says.free))
                    .set("host_groups", Json(Json::Array(says.groups.begin(), says.groups.end()))));

            if (says.tells)
            {
                reports.push(Json()
                                 .set("type", "software")
                                 .set("machine", machine)
                                 .set("catalog", 1)
                                 .set("manager", "")
                                 .set("packages", packages)
                                 .set("missing", says.missing));
            }

            const Json seen = Json().set("everyday", 0).set("protected", 0).set("software", serials[machine]);
            const Json files =
                TestMachines::report(s->server(), machine,
                                     Json()
                                         .set("reports", reports)
                                         .set("machine", machine)
                                         .set("host_groups", Json(Json::Array(says.groups.begin(), says.groups.end())))
                                         .set("settings_seen", seen))["settings"];
            for (const Json& one : files.array())
            {
                std::string why;
                const auto f = SettingsFile::open(one["file"].asString(), one["signature"].asString(), now(), machine,
                                                  Time::now(), &why);
                REQUIRE_MESSAGE((f && f->part == SettingsSchema::Part::Software), why);
                kept[machine] = f->settings;
                serials[machine] = f->serial;
            }

            return kept[machine];
        }

        std::vector<std::string> assigned(const std::string& machine, const Says& says = {})
        {
            const Json all = report(machine, says);
            std::vector<std::string> ids;

            for (const auto& [p, one] : all["assigned"].object())
            {
                ids.push_back(p + (one["required"].asBool() ? "!" : ""));
            }

            return ids;
        }

        std::int64_t number(const std::string& machine, const char* package)
        {
            return kept[machine]["assigned"][package]["number"].asInt();
        }

        AccountsServer::Answer get(const std::string& path) { return s->call("GET", path, admin); }

        AccountsServer::Answer make(const std::string& body, int reach = 100, const std::string& who = {})
        {
            return s->call("POST", "/admin/assignments", who.empty() ? admin : who, json(body).set("reach", reach));
        }

        std::string made(const std::string& body, int reach = 100)
        {
            const auto a = make(body, reach);
            REQUIRE_MESSAGE(a.status == 200, a.text);
            return "/admin/assignments/" + std::to_string(a.body["id"].asInt());
        }

        AccountsServer::Answer tags(const std::string& machine, const std::string& list, const std::string& who = {})
        {
            return s->call("PUT", "/admin/machines/" + machine + "/about", who.empty() ? admin : who,
                           Json().set("tags", json(list)));
        }

        AccountsServer::Answer groups(const std::string& list, const std::string& who = {})
        {
            return s->call(
                "PUT", "/admin/smart-groups", who.empty() ? admin : who,
                Json().set("groups", json(list)).set("revision", get("/admin/smart-groups").body["revision"]));
        }

        bool minute() { return TestMachines::followAssignments(s->server(), clock); }
    };

    using Ids = std::vector<std::string>;

public:
    void selectorsAreReadStrictly()
    {
        std::string why;
        const std::string full =
            R"({"except":{"machines":["aaaaaaaa"]},"groups":["lab"],"smart":["full"],"tags":["role.kiosk"]})";
        const auto s = MachineSelector::parse(json(full), &why);
        REQUIRE_MESSAGE(s, why);
        UPDRAFT_COMPARE(s->toJson().dump(), json(full).dump());
        REQUIRE((MachineSelector::parse(json(R"({"all":true})"), &why) &&
                 MachineSelector::parse(json(R"({"all":true,"except":{"tags":["x"]}})"), &why)));

        for (const char* bad :
        {
            "[]", "{}", "7", R"({"all":false})", R"({"all":1})", R"({"all":true,"tags":["x"]})", R"({"tags":[]})",
            R"({"tags":"x"})", R"({"tags":["A B"]})", R"({"tags":[7]})", R"({"machines":["../etc"]})",
            R"({"machines":["abc"]})", R"({"smart":["a b"]})", R"({"groups":[""]})", R"({"tags":["x"],"more":[]})",
            R"({"except":{"tags":["x"]}})", R"({"tags":["x"],"except":{"all":true}})", R"({"tags":["x"],"except":[]})"
        })
        {
            REQUIRE_MESSAGE(!MachineSelector::parse(json(bad), &why), bad);
        }
    }

    // Unknown is not yes, and not no either.
    void whichMachinesMatch()
    {
        const auto smart =
            fleet::SmartGroups::parse(
                json(
                    R"([{"id":"full","name":"Full","where":"disk.free < 10 GB"},{"id":"lab","name":"Lab","where":"not tag.lab.set == true and disk.free < 10 GB"}])"),
                nullptr)
                ->conditions();

        const MachineSelector::Subject low
        {
            "aaaaaaaa",
            { "g" },
            { "x" },
            Json().set("disk.free_gb", 5.0)
        };

        const MachineSelector::Subject roomy
        {
            "bbbbbbbb",
            {},
            {},
            Json().set("disk.free_gb", 50.0)
        };

        const MachineSelector::Subject quiet
        {
            "cccccccc",
            {},
            { "x" },
            Json(Json::Object{})
        };

        const auto says = [&](const char* text, const MachineSelector::Subject& m)
        {
            return MachineSelector::parse(json(text), nullptr)->matches(m, smart);
        };

        REQUIRE((says(R"({"all":true})", quiet) == Verdict::Pass && says(R"({"groups":["g"]})", low) == Verdict::Pass &&
                 says(R"({"groups":["g"]})", roomy) == Verdict::Fail));
        REQUIRE((says(R"({"smart":["full"]})", low) == Verdict::Pass &&
                 says(R"({"smart":["full"]})", roomy) == Verdict::Fail &&
                 says(R"({"smart":["full"]})", quiet) == Verdict::Unknown));
        REQUIRE((says(R"({"smart":["full"],"tags":["x"]})", quiet) == Verdict::Pass)); // the tag is enough
        REQUIRE((says(R"({"all":true,"except":{"smart":["full"]}})", quiet) ==
                 Verdict::Unknown)); // it may be one of those left out
        REQUIRE((says(R"({"all":true,"except":{"tags":["x"]}})", low) == Verdict::Fail &&
                 says(R"({"smart":["gone"]})", low) == Verdict::Unknown));
        const auto steering =
            MachineSelector::parse(json(R"({"tags":["a"],"smart":["lab"],"except":{"tags":["b"]}})"), nullptr)
                ->steeredBy(smart);
        REQUIRE(steering == std::set<std::string>{ "a", "b", "lab" });
    }

    // Sent once: to the machines of that moment, until it is there.
    void onceIsForThoseOfNow()
    {
        Bench b;

        for (int i = 1; i <= 3; ++i)
        {
            b.report(id(i), { { i < 3 ? "lab" : "desk" }, {} });
        }

        const auto preview = b.post("/admin/assignments/preview", json(R"({"target":{"groups":["lab"]}})"));
        REQUIRE_MESSAGE((preview.body["machines"].size() == 2 && preview.body["undetermined"].asInt() == 0),
                        preview.text);
        UPDRAFT_COMPARE(b.make(R"({"packages":["fix"],"target":{"groups":["lab"]}})", 1).status,
                        409); // more than was shown
        const std::string at = b.made(R"({"packages":["fix","tool"],"target":{"groups":["lab"]}})", 2);
        REQUIRE((b.assigned(id(1), { { "lab" }, {} }) == Ids{ "fix", "tool" } &&
                 b.assigned(id(3), { { "desk" }, {} }).empty()));
        b.report(id(4), { { "lab" }, {} }); // it came later
        b.minute();
        REQUIRE(b.assigned(id(4), { { "lab" }, {} }).empty());

        const std::int64_t first = b.number(id(1), "fix");
        b.report(id(1), { { "lab" }, { "fix" }, Json().set("tool", Json().set("number", first).set("why", "failed")) });
        Json one = b.get(at).body;
        REQUIRE_MESSAGE((one["has"].asInt() == 0 && one["missing"].asInt() == 2 && one["rows"].size() == 4),
                        one.dump());
        UPDRAFT_COMPARE(one["rows"][1]["why"].asString(), std::string("failed"));
        UPDRAFT_COMPARE(b.post(at + "/retry", Json(Json::Object{})).body["machines"].asInt(), std::int64_t(2));
        UPDRAFT_COMPARE(b.get(at).body["rows"][1]["why"].asString(), std::string()); // that was about the time before
        b.assigned(id(1), { { "lab" }, { "fix" } });
        REQUIRE(b.number(id(1), "tool") > first);
        b.minute();
        REQUIRE(b.assigned(id(1), { { "lab" }, { "fix" } }) == Ids{ "fix", "tool" });
        b.report(id(1), { { "lab" }, { "fix", "tool" } });
        REQUIRE(b.minute());
        REQUIRE(b.assigned(id(1), { { "lab" }, { "fix", "tool" } }).empty()); // there: nothing more to say
        UPDRAFT_COMPARE(b.get(at).body["has"].asInt(), std::int64_t(1));
        // somebody at the other one took it off again: that is accepted
        b.report(id(2), { { "lab" }, {} });
        const Json removed = Json().set("number", b.number(id(2), "fix")).set("why", "removed");
        b.report(id(2), { { "lab" }, {}, Json().set("fix", removed).set("tool", removed) });
        REQUIRE(b.minute());
        REQUIRE(b.assigned(id(2), { { "lab" }, {} }).empty());
        UPDRAFT_COMPARE(b.get(at).body["rows"][2]["why"].asString(), std::string("removed"));
        b.clock += std::chrono::hours(24 * 31);
        REQUIRE(b.minute());
        UPDRAFT_COMPARE(b.get("/admin/assignments").body["assignments"].size(), std::size_t(0));
    }

    // A standing one goes on: machines that match later get it, those that no longer do are let go.
    void standingFollowsTheFleet()
    {
        Bench b;

        for (int i = 1; i <= 2; ++i)
        {
            b.report(id(i));
        }

        REQUIRE(b.tags(id(1), R"(["kiosk"])").status == 200);
        REQUIRE(b.groups(R"([{"id":"full","name":"Full","where":"disk.free < 10 GB"}])").status == 200);
        const std::string at =
            b.made(R"({"packages":["fix"],"target":{"tags":["kiosk"]},"standing":true,"required":true})");
        const std::string low = b.made(R"({"collection":"kit","target":{"smart":["full"]},"standing":true})", 0);
        REQUIRE((b.assigned(id(1)) == Ids{ "fix!" } && b.assigned(id(2)).empty()));
        REQUIRE(b.tags(id(2), R"(["kiosk"])").status == 200);
        REQUIRE(b.assigned(id(2)) == Ids{ "fix!" }); // at once, without waiting for the minute
        b.report(id(2), { {}, { "fix" }, Json::Object{}, 5 });
        b.minute();
        REQUIRE(b.assigned(id(2), { {}, { "fix" }, Json::Object{}, 5 }) ==
                Ids{ "fix!", "tool" });                          // one is required by the other
        b.report(id(5), { {}, {}, Json::Object{}, 100, false }); // it doesn't say what it has
        REQUIRE(b.tags(id(5), R"(["kiosk"])").status == 200);
        UPDRAFT_COMPARE(b.get(at).body["unknown"].asInt(), std::int64_t(1));
        // what a machine doesn't tell is no reason to let it go
        b.report(id(2), { {}, { "fix" }, Json::Object{}, -1 });
        b.minute();
        REQUIRE(b.assigned(id(2), { {}, { "fix" }, Json::Object{}, -1 }) == Ids{ "fix!", "tool" });
        b.report(id(2), { {}, { "fix" }, Json::Object{}, 5 });
        // the collection gains one
        b.software.catalog.collections[0].packages = { "fix", "other", "tool" };
        b.publish();
        REQUIRE(b.minute());
        REQUIRE(b.assigned(id(2), { {}, { "fix" }, Json::Object{}, 5 }) == Ids{ "fix!", "other", "tool" });
        // no longer one of them
        REQUIRE(b.tags(id(2), "[]").status == 200);
        REQUIRE(b.assigned(id(2), { {}, { "fix" }, Json::Object{}, 5 }) == Ids{ "fix", "other", "tool" });
        REQUIRE(b.s->call("DELETE", low, b.admin).status == 200);
        REQUIRE(b.assigned(id(2), { {}, { "fix" } }).empty());

        for (const char* event : { "software-assigned", "assignment-grew", "assignment-ended" })
        {
            REQUIRE_MESSAGE(b.recorded(event, "machines") + b.recorded(event, "packages") > 0, event);
        }
    }

    // Many at once is more often a mistake than a wish.
    void itAsksBeforeItReachesMany()
    {
        Bench b;

        for (int i = 1; i <= 10; ++i)
        {
            b.report(id(i));
        }

        const std::string at = b.made(R"({"packages":["fix"],"target":{"groups":["lab"]},"standing":true})", 0);

        for (int i = 1; i <= 3; ++i)
        {
            b.report(id(i), { { "lab" }, {} });
        }

        REQUIRE(b.minute());
        UPDRAFT_COMPARE(b.get(at).body["machines"].asInt(), std::int64_t(3));
        b.report(id(4), { { "lab" }, {} });
        REQUIRE(b.minute());
        Json one = b.get(at).body;
        REQUIRE_MESSAGE((one["machines"].asInt() == 3 && one["asks"].asInt() == 1),
                        one.dump()); // the fourth on one day
        REQUIRE(b.assigned(id(4), { { "lab" }, {} }).empty());
        REQUIRE(!b.minute());

        for (int i = 5; i <= 6; ++i)
        {
            b.report(id(i), { { "lab" }, {} });
        }

        b.minute();
        UPDRAFT_COMPARE(b.post(at + "/confirm", Json().set("reach", 1)).status, 409); // it was one when somebody looked
        UPDRAFT_COMPARE(b.post(at + "/confirm", Json(Json::Object{})).status, 409);
        UPDRAFT_COMPARE(b.post(at + "/confirm", Json().set("reach", 3)).body["machines"].asInt(), std::int64_t(3));
        one = b.get(at).body;
        REQUIRE_MESSAGE((one["machines"].asInt() == 6 && !one.contains("asks")), one.dump());
        REQUIRE(b.assigned(id(4), { { "lab" }, {} }) == Ids{ "fix" });
        b.report(id(7), { { "lab" }, {} });
        b.clock += std::chrono::hours(25);
        REQUIRE(b.minute()); // another day
        UPDRAFT_COMPARE(b.get(at).body["machines"].asInt(), std::int64_t(7));
        REQUIRE(b.recorded("assignment-asks", "machines"));
    }

    void whatIsRefused()
    {
        Bench b;
        b.report(id(1));

        for (const char* bad :
             {
                 R"({"packages":["fix"]})", R"({"packages":[],"target":{"all":true}})",
                 R"({"packages":["nope"],"target":{"all":true}})", R"({"collection":"nope","target":{"all":true}})",
                 R"({"packages":["fix"],"target":{"smart":["nope"]}})",
                 R"({"packages":["fix"],"target":{"all":true},"required":true})",
                 R"({"packages":[7],"target":{"all":true}})"
             })
        {
            REQUIRE_MESSAGE(b.make(bad).status == 400, bad);
        }

        UPDRAFT_COMPARE(b.make(R"({"packages":["fix"],"target":{"groups":["nobody"]}})").status, 409);
        UPDRAFT_COMPARE(b.post("/admin/assignments", json(R"({"packages":["fix"],"target":{"all":true}})")).status,
                        409); // without saying how many

        for (const char* path : { "/admin/assignments/9", "/admin/assignments/x" })
        {
            UPDRAFT_COMPARE(b.get(path).status, 404);
        }

        UPDRAFT_COMPARE(b.post("/admin/assignments/9/retry", Json(Json::Object{})).status, 404);
        // not around it, as a setting
        UPDRAFT_COMPARE(
            b.s->call("PUT", "/admin/machine-settings", b.admin,
                      json(R"({"scope":"fleet","name":"","set":{"assigned":{"fix":{"number":1,"required":true}}}})"))
                .status,
            400);
        // a machine's report can't bring in anything odd
        const auto stored = [&](const Json& missing)
        {
            const Json one = Json()
                                 .set("type", "software")
                                 .set("machine", id(1))
                                 .set("catalog", 1)
                                 .set("manager", "")
                                 .set("packages", Json::Array{})
                                 .set("missing", missing);
            return TestMachines::report(
                       b.s->server(), id(1),
                       Json().set("reports", Json(Json::Array{ one })).set("machine", id(1)))["accepted"]
                .asInt();
        };

        UPDRAFT_COMPARE(stored(json(R"({"fix":{"number":1,"why":"no-version"}})")), std::int64_t(1));

        for (const char* bad :
             {
                 "[1]", R"({"../x":{"number":1,"why":""}})", R"({"fix":{"number":1,"why":"<b>"}})",
                 R"({"fix":{"why":""}})", R"({"fix":{"number":1,"why":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}})"
             })
        {
            UPDRAFT_COMPARE(stored(json(bad)), std::int64_t(0));
        }
    }

    // The server signs what follows, so nobody else may cause it; not by what decides about it either.
    void whoMaySayIt()
    {
        Bench b;
        b.report(id(1));
        const std::string olga = b.s->token("olga");
        const std::string vera = b.s->token("vera");
        const std::string adam = b.s->token("adam");
        const std::string shared = b.s->options().adminToken;
        const char* full =
            R"([{"id":"full","name":"Full","where":"disk.free < 10 GB and tag.spare.set == true"},{"id":"idle","name":"Idle","where":"disk.free < 1 GB"}])";
        REQUIRE(b.groups(full, olga).status == 200);
        REQUIRE(b.tags(id(1), R"(["kiosk"])", olga).status == 200);
        const std::string at =
            b.made(R"({"packages":["fix"],"target":{"tags":["kiosk"],"smart":["full"]},"standing":true})");

        for (const std::string& who : { olga, vera, shared })
        {
            UPDRAFT_COMPARE(b.make(R"({"packages":["fix"],"target":{"all":true}})", 100, who).status, 403);
            UPDRAFT_COMPARE(b.s->call("DELETE", at, who).status, 403);

            for (const char* what : { "/confirm", "/retry" })
            {
                UPDRAFT_COMPARE(b.s->call("POST", at + what, who, Json().set("reach", 9)).status, 403);
            }

            UPDRAFT_COMPARE(b.s->call("GET", at, who).status, 200);
        }

        for (const std::string& who : { olga, shared })
        {
            for (const char* list : { "[]", R"(["kiosk","spare"])" })
            {
                const auto a = b.tags(id(1), list, who);
                REQUIRE_MESSAGE((a.status == 403 && Text::contains(a.text, "decides which software")), a.text);
            }

            REQUIRE(b.tags(id(1), R"(["kiosk","free"])", who).status == 200); // any other tag as ever
            UPDRAFT_COMPARE(b.groups(R"([{"id":"full","name":"Full","where":"disk.free < 1000 GB"}])", who).status,
                            403);
        }

        REQUIRE(b.groups(R"([{"id":"full","name":"Quite full","where":"disk.free < 10 GB and tag.spare.set == true"}])",
                         olga)
                    .status == 200);
        UPDRAFT_COMPARE(b.groups("[]").status, 409);                   // it is in use
        const auto bare = b.tags(id(1), R"(["kiosk","spare"])", adam); // an admin with a password alone
        REQUIRE_MESSAGE((bare.status == 403 && bare.body["set_up"].asBool()), bare.text);
        REQUIRE(
            b.groups(R"([{"id":"full","name":"Full","where":"disk.free < 1000 GB"}])", adam).body["set_up"].asBool());
        b.s->enrol(adam);
        b.s->answersCodes = false;
        b.s->clock += 3600; // and one who showed the code too long ago
        REQUIRE(b.tags(id(1), R"(["kiosk","spare"])", adam).body["confirm"].asBool());
        REQUIRE(
            b.groups(R"([{"id":"full","name":"Full","where":"disk.free < 1000 GB"}])", adam).body["confirm"].asBool());
        b.s->answersCodes = true;
        REQUIRE(b.tags(id(1), R"(["kiosk","spare"])", adam).status == 200);
        REQUIRE(b.s->call("DELETE", at, adam).status == 200);
        REQUIRE(b.tags(id(1), "[]", olga).status == 200);
    }

    void requestsAreAnswered()
    {
        Bench b;
        const auto ask = [&](const std::string& machine, const char* package)
        {
            const Json one = Json()
                                 .set("type", "software_request")
                                 .set("machine", machine)
                                 .set("package", package)
                                 .set("note", "please");
            TestMachines::report(b.s->server(), machine,
                                 Json().set("reports", Json(Json::Array{ one })).set("machine", machine));
        };

        const auto requests = [&]
        {
            return b.get("/admin/software-requests").body["requests"];
        };

        b.report(id(1));

        for (const char* p : { "fix", "tool", "other" })
        {
            ask(id(1), p);
        }

        const auto answer = [&](std::int64_t which, bool yes, const std::string& who = {})
        {
            return b.s
                ->call("POST", "/admin/software-requests/" + std::to_string(which), who.empty() ? b.admin : who,
                       Json().set("approve", yes))
                .status;
        };

        const Json all = requests();
        REQUIRE(all.size() == 3);
        UPDRAFT_COMPARE(answer(all[0]["id"].asInt(), true, b.s->token("olga")), 403);
        UPDRAFT_COMPARE(answer(all[0]["id"].asInt(), true), 200);
        UPDRAFT_COMPARE(answer(all[1]["id"].asInt(), false), 200);
        UPDRAFT_COMPARE(answer(all[1]["id"].asInt(), true), 404); // somebody was faster
        REQUIRE(b.assigned(id(1)) == Ids{ "fix" });
        UPDRAFT_COMPARE(b.kept[id(1)]["declined"].dump(), std::string(R"(["tool"])"));
        ask(id(1), "tool"); // once more: the answer no longer counts
        REQUIRE(b.report(id(1))["declined"].isNull());
        b.report(id(1), { {}, { "other", "fix" } });
        REQUIRE(b.minute()); // it got there another way
        UPDRAFT_COMPARE(requests().size(), std::size_t(1));
        REQUIRE((b.recorded("software-request-approved", "fix") && b.recorded("software-request-declined", "tool")));
        UPDRAFT_COMPARE(answer(requests()[0]["id"].asInt(), false), 200);
        b.clock += std::chrono::hours(24 * 31);
        REQUIRE(b.minute());
        REQUIRE(b.report(id(1))["declined"].isNull());
    }

    // Where the server may sign nothing, a person does it for it.
    void aServerThatApprovesNothing()
    {
        Bench b(false);
        const std::string alex = b.fleet.person("sue", { "software" });
        b.publishFleet();
        b.report(id(1));
        b.made(R"({"packages":["fix"],"target":{"all":true},"standing":true})");
        REQUIRE(b.assigned(id(1)).empty());
        const Json files = b.get("/admin/machine-settings/waiting").body["files"];
        REQUIRE(files.size() == 1);
        std::string why;
        const auto shown = keys::MachineDesk::waiting(Json().set("files", files), &why);
        REQUIRE_MESSAGE(
            (shown && keys::MachineDesk::describe(*shown) ==
                          std::vector<std::string>{ "install fix (1 machine: " + id(1).substr(0, 8) + ")" }),
            why);
        // The server says what was there before, so a removal it hides is said all the same.
        UPDRAFT_COMPARE(keys::MachineDesk::rest(*shown),
                        std::vector<std::string>{ "Software that is not listed is no longer assigned." });
        auto emptied = *shown;
        emptied[0].file.settings = Json(Json::Object{});
        UPDRAFT_COMPARE(keys::MachineDesk::rest(emptied).back(),
                        "Nothing at all is listed for: " + id(1).substr(0, 8) + ".");
        const std::string text = files[0]["file"].asString();
        const auto sent =
            b.post("/admin/machine-settings/signed",
                   Json().set("files", Json(Json::Array
                   {
                       Json()
                           .set("file", text)
                           .set("signature", Signatures::file(DocumentKind::Settings,
                                                              text, alex))
                   })));
        REQUIRE_MESSAGE(sent.status == 200, sent.text);
        REQUIRE(b.assigned(id(1)) == Ids{ "fix" });
    }

    void fromTheCommandLine()
    {
        Bench b;

        for (int i = 1; i <= 2; ++i)
        {
            b.report(id(i), { { "lab" }, {} });
        }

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

        const auto good = [&](const std::vector<std::string>& args, const std::string& part)
        {
            const int code = run(args);
            REQUIRE_MESSAGE((code == 0 && Text::contains(said, part)), said);
        };

        good({ "assign" }, "nothing is assigned");
        good({ "assign", "add", "fix", "tool", "--group", "lab", "--except-machine", id(2), "--yes" },
             "reaches 1 machine.");
        good({ "assign", "add", "--collection", "kit", "--all", "--standing", "--required", "--yes" },
             "reaches 2 machines.");
        good({ "assign" }, "2   collection kit (fix, tool)   for all machines   required");
        REQUIRE_MESSAGE(Text::contains(said, "1   fix, tool   for group lab, but not machine " + id(2) + "   once"),
                        said);
        good({ "assign", "show", "1" }, "on its way");
        good({ "assign", "retry", "2" }, "2 machines");
        good({ "assign", "confirm", "2" }, "nothing waits");
        good({ "assign", "end", "2" }, "stays");
        UPDRAFT_COMPARE(run({ "assign", "add", "fix", "--all" }), 1); // nobody said yes

        for (const auto& wrong :
             std::vector<std::vector<std::string>>
             {
                 { "assign", "add", "fix" },
                 { "assign", "add", "--all" },
                 { "assign", "add", "fix", "--all", "--required" },
                 { "assign", "end" },
                 { "assign", "end", "x" },
                 { "assign", "what", "1" },
                 { "requests", "approve" }
             })
        {
            UPDRAFT_COMPARE(run(wrong), 2);
        }

        good({ "requests" }, "nobody asked");
        const Json one = Json()
                             .set("type", "software_request")
                             .set("machine", id(1))
                             .set("package", "other")
                             .set("note", "for the\ndrawings");
        TestMachines::report(b.s->server(), id(1),
                             Json().set("reports", Json(Json::Array{ one })).set("machine", id(1)));
        good({ "requests" }, "for the drawings");
        good({ "requests", "approve", "1" }, "to be installed");
        REQUIRE(b.assigned(id(1), { { "lab" }, {} }) == Ids{ "fix", "other", "tool" });
        TestMachines::report(
            b.s->server(), id(2),
            Json().set("reports", Json(Json::Array{ Json(one).set("machine", id(2)) })).set("machine", id(2)));
        good({ "requests" }, "for the drawings");
        good(
            { "requests", "deny", std::to_string(b.get("/admin/software-requests").body["requests"][0]["id"].asInt()) },
            "");
        good({ "requests" }, "nobody asked");
        const auto got = b.assigned(id(2), { { "lab" }, {} });
        REQUIRE(std::ranges::find(got, "other") == got.end());
    }

    // A real agent hears of it over its open line, and says what became of it.
    void aRealAgent()
    {
        Bench b;
        const auto policy = b.change(Bench::promote("1.0.0"));
        REQUIRE_MESSAGE(policy.status == 200, policy.text);
        const std::string dir = b.dir.path() + "/m";
        TestMachines::letIn(b.s->server(), dir);
        const Json config =
            Json()
                .set("scope", "user")
                .set("source", Json()
                                   .set("kind", "https")
                                   .set("url", (b.updates.starts_with('/') ? "file://" : "file:///") + b.updates + "/"))
                .set("products", Json::Array{})
                .set("state_dir", dir)
                .set("root_certificate", base::Crypto::toBase64(b.fleet.root.front().der()))
                .set("machine_id", "m")
                .set("ipc_name", dir + "/s")
                .set("startup_delay_ms", 0)
                .set("report", Json()
                                   .set("url", b.s->base() + "/v1/report")
                                   .set("live", true)
                                   .set("commands", true)
                                   .set("software", true));
        REQUIRE(Fs::writeFileAtomic(dir + "/agent.json", config.dump(), Fs::Access::Private));
        test::Process p;
        p.setProcessChannelMode(test::Process::MergedChannels);
        p.start(UPDRAFTD_EXE, { "--config", dir + "/agent.json" });
        REQUIRE(p.waitForStarted());
        const auto until = [](const std::function<bool()>& f)
        {
            for (int i = 0; i < 600; ++i)
            {
                if (f())
                {
                    return true;
                }

                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }

            return false;
        };

        const auto stop = [&]
        {
            p.kill();
            p.waitForFinished(5000);
            return p.readAll();
        };

        const auto done = [&]
        {
            return b.get("/admin/machines").body["machines"][0]["software"].isObject();
        };

        if (!until(done))
        {
            FAIL("it never told what it has: " << stop());
        }

        const std::string at = b.made(R"({"packages":["fix"],"target":{"all":true}})");
        const auto hasNoVersion = [&]
        {
            return b.get(at).body["rows"][0]["why"].asString() == "no-version";
        };

        const bool said = until(hasNoVersion);
        const std::string log = stop();
        REQUIRE_MESSAGE(said, (b.get(at).text + log));
    }
};

UPDRAFT_CASE(TstAssignments, selectorsAreReadStrictly)
UPDRAFT_CASE(TstAssignments, whichMachinesMatch)
UPDRAFT_CASE(TstAssignments, onceIsForThoseOfNow)
UPDRAFT_CASE(TstAssignments, standingFollowsTheFleet)
UPDRAFT_CASE(TstAssignments, itAsksBeforeItReachesMany)
UPDRAFT_CASE(TstAssignments, whatIsRefused)
UPDRAFT_CASE(TstAssignments, whoMaySayIt)
UPDRAFT_CASE(TstAssignments, requestsAreAnswered)
UPDRAFT_CASE(TstAssignments, aServerThatApprovesNothing)
UPDRAFT_CASE(TstAssignments, fromTheCommandLine)
UPDRAFT_CASE(TstAssignments, aRealAgent)
