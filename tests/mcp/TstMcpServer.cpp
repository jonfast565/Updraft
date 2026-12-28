// /mcp of the fleet server: who gets in, what each access key may do, that every endpoint is a tool or left out on
// /purpose, and what the tools do.
#include "../../apps/updraft-fleet-server/CommandDrafts.h"
#include "../../apps/updraft-fleet-server/McpAnswer.h"
#include "../../apps/updraft-fleet-server/McpDoor.h"
#include "../fleet_server/ApprovalBench.h"
#include "support/Answered.h"
#include "support/TestCatalogue.h"
#include "support/TestUtil.h"
#include "updraft/accounts/Access.h"
#include "updraft/accounts/EndpointTable.h"
#include "updraft/fleet/CommandDraft.h"

#include <set>

using namespace updraft;
using accounts::KeyScope;
using accounts::KeyScopes;
using accounts::Role;
using base::Json;
using test::AccountsServer;
using test::TestMachines;

class TstMcpServer
{
    static Json json(const std::string& text)
    {
        std::string why;
        const auto parsed = Json::parse(text, &why);

        REQUIRE_MESSAGE(parsed, (why + text));
        return *parsed;
    }

    static Json words(const std::string& all)
    {
        Json out = Json::Array{};

        for (const std::string& w : base::Text::split(all, ' '))
        {
            out.push(w);
        }

        return out;
    }

    struct Reply
    {
        int status;
        Json body;
    };

    struct Result
    {
        std::string failure;
        Json value;
    };

    // Somebody with access keys at a server that has /mcp.
    struct Client
    {
        AccountsServer& s;

        Reply post(const std::string& key, const Json& message, const std::map<std::string, std::string>& headers = {},
                   const std::string& method = "POST") const
        {
            io::HttpRequest request;
            request.method = method;
            request.url = s.base() + "/mcp";

            if (method == "POST")
            {
                request.body = message.dump();
            }

            request.setHeader("Content-Type", "application/json");

            if (!key.empty())
            {
                request.setHeader("Authorization", "Bearer " + key);
            }

            for (const auto& [n, v] : headers)
            {
                request.setHeader(n, v);
            }

            const auto result = test::Fetch::run(request);

            return { result.status, Json::parse(result.body).value_or(Json()) };
        }

        Result call(const std::string& key, const std::string& tool, const Json& arguments = Json::Object{}) const
        {
            s.clock += 2; // so that the limit never counts here

            const auto answer = post(key, Json()
                                              .set("jsonrpc", "2.0")
                                              .set("id", 1)
                                              .set("method", "tools/call")
                                              .set("params", Json().set("name", tool).set("arguments", arguments)));

            if (answer.body.contains("error"))
            {
                return { answer.body["error"]["message"].asString(), {} };
            }

            REQUIRE_MESSAGE(answer.body["result"].isObject(), answer.body.dump());

            const Json& result = answer.body["result"];

            if (result["isError"].asBool())
            {
                return { result["content"][0]["text"].asString(), {} };
            }

            return { {}, result["structuredContent"] };
        }

        Json good(const std::string& key, const std::string& tool, const Json& arguments = Json::Object{}) const
        {
            const auto answer = call(key, tool, arguments);

            REQUIRE_MESSAGE(answer.failure.empty(), (tool + ": " + answer.failure));
            return answer.value;
        }

        std::set<std::string> tools(const std::string& key) const
        {
            s.clock += 2;

            std::set<std::string> names;

            const Json listed = post(key, json(R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})")).body["result"];
            for (const Json& t : listed["tools"].array())
            {
                names.insert(t["name"].asString());
            }

            return names;
        }

        std::string key(const std::string& session, const std::string& scopes, const std::string& name = "laptop",
                        int days = 30) const
        {
            const auto answer = s.call("POST", "/admin/access-keys", session,
                                       Json()
                                           .set("password", AccountsServer::kPassword)
                                           .set("name", name)
                                           .set("scopes", words(scopes))
                                           .set("days", days));

            REQUIRE_MESSAGE(answer.status == 200, answer.text);
            return answer.body["key"].asString();
        }
    };

    struct Bench
    {
        AccountsServer s;
        Client c
        {
            s
        };
        std::string viewer;
        std::string op;
        std::string admin;

        Bench()
        {
            s.options().mcp = true;
            s.start();

            for (const Role r : { Role::Viewer, Role::Operator, Role::Admin })
            {
                s.add(accounts::Roles::name(r), r);
            }

            viewer = s.token("viewer");
            op = s.token("operator");
            admin = s.token("admin");
            s.enrol(admin);
            s.answersCodes = true;
        }

        void machine(const std::string& id = AccountsServer::kMachine, double free = 5)
        {
            Json reports = Json::Array{};

            reports.push(Json()
                             .set("type", "telemetry")
                             .set("machine", id)
                             .set("platform", "macos-arm64")
                             .set("agent", "1.2.0")
                             .set("label", "Lab " + id.substr(0, 4))
                             .set("facts", Json().set("disk.free_gb", free))
                             .set("host_groups", Json(Json::Array{})));
            TestMachines::report(s.server(), id, Json().set("reports", reports).set("machine", id));
        }
    };

    static Role leastRole(accounts::Access access)
    {
        return access == accounts::Access::Viewer     ? Role::Viewer
               : access == accounts::Access::Operator ? Role::Operator
                                                      : Role::Admin;
    }

    static void hasItsToolsOnly(const Bench& bench, const std::string& key, Role role,
                                const std::set<std::string>& granted, const std::string& scopes)
    {
        const auto shown = bench.c.tools(key);
        for (const auto& entry : McpTools::all())
        {
            const std::string& tool = entry.tool.name;
            const auto* endpoint = McpTools::endpoint(entry);
            const bool may = !endpoint || (granted.contains(KeyScopes::name(*KeyScopes::of(*endpoint))) &&
                                           accounts::Roles::covers(role, leastRole(endpoint->access)));

            REQUIRE_MESSAGE((shown.contains(tool) == may), (tool + " with " + scopes));

            if (!may)
            {
                REQUIRE(bench.c.call(key, tool).failure.starts_with("Unknown tool, or this access key may not use it"));
            }
        }
    }

public:
    // "All functions": a new endpoint has to be a tool, or say here why it isn't.
    void everyEndpointIsAToolOrLeftOut()
    {
        std::set<std::pair<std::string_view, std::string_view>> tools;
        std::set<std::pair<std::string_view, std::string_view>> left;
        std::set<std::pair<std::string_view, std::string_view>> known;

        for (const auto& e : accounts::EndpointTable::all())
        {
            known.emplace(e.method, e.pattern);
        }

        for (const auto& e : McpTools::all())
        {
            if (!e.pattern.empty())
            {
                tools.emplace(e.method, e.pattern);
            }
        }

        for (const auto& l : McpTools::leftOut())
        {
            left.emplace(l.method, l.pattern);
            REQUIRE_MESSAGE(l.why.size() > 10, std::string(l.pattern));
        }

        for (const auto& k : known)
        {
            REQUIRE_MESSAGE(tools.contains(k) != left.contains(k),
                            (std::string(k.first) + " " + std::string(k.second)));
        }

        for (const auto& k : tools)
        {
            REQUIRE_MESSAGE(known.contains(k), std::string(k.second));
        }

        for (const auto& k : left)
        {
            REQUIRE_MESSAGE(known.contains(k), std::string(k.second));
        }
    }

    void everyToolIsWellDescribed()
    {
        std::set<std::string> names;
        for (const auto& e : McpTools::all())
        {
            const std::string& name = e.tool.name;

            REQUIRE_MESSAGE((mcp::Tool::validName(name) && names.insert(name).second && !e.tool.title.empty() &&
                             e.tool.about.size() > 15),
                            name);
            REQUIRE_MESSAGE((e.run || !e.pattern.empty()), name);

            const auto* at = McpTools::endpoint(e);

            if (!at)
            {
                continue;
            }

            const auto needs = KeyScopes::of(*at);

            REQUIRE_MESSAGE(needs, name); // no tool for what is only a person's
            REQUIRE_MESSAGE((e.tool.reads == (*needs == KeyScope::Read || *needs == KeyScope::Private)), name);

            std::size_t stars = 0;
            std::size_t paths = 0;

            for (const char c : e.pattern)
            {
                stars += c == '*';
            }

            for (const auto& p : e.params)
            {
                paths += p.place == McpTools::Place::Path;
            }

            REQUIRE_MESSAGE((stars == paths), name);
        }
    }

    void whoGetsIn()
    {
        Bench bench;
        const Json ping = json(R"({"jsonrpc":"2.0","id":1,"method":"ping"})");
        const std::string key = bench.c.key(bench.op, "read private change");

        UPDRAFT_COMPARE(bench.c.post(key, ping).status, 200);

        for (const std::string& no :
        {
            std::string(), std::string("shared"), bench.op, key + "0", key.substr(0, key.size() - 1),
            std::string("updraft_key_")
        })
        {
            UPDRAFT_COMPARE(bench.c.post(no, ping).status, 401);
        }

        UPDRAFT_COMPARE(bench.c.post(key, ping, { { "Origin", "http://127.0.0.1" } }).status, 403);

        for (const char* method : { "GET", "DELETE", "PUT" })
        {
            UPDRAFT_COMPARE(bench.c.post(key, ping, {}, method).status, 405);
        }

        // nowhere else, whatever it is for
        for (const auto& e : accounts::EndpointTable::all())
        {
            if (e.access == accounts::Access::Open)
            {
                continue;
            }

            const auto answer =
                bench.s.call(std::string(e.method), base::Text::replaceAll(std::string(e.pattern), "*", "x"), key);

            REQUIRE_MESSAGE(answer.status == 401, std::string(e.pattern));
        }

        AccountsServer off;

        off.start();
        UPDRAFT_COMPARE(Client{ off }.post(key, ping).status, 404);
    }

    // One key, one limit; another one is not held up.
    void aKeyThatAsksTooOftenWaits()
    {
        Bench bench;
        const Json ping = json(R"({"jsonrpc":"2.0","id":1,"method":"ping"})");
        const std::string busy = bench.c.key(bench.op, "read");
        const std::string other = bench.c.key(bench.op, "read", "other");
        int refused = 0;

        for (int i = 0; i < 125; ++i)
        {
            refused += bench.c.post(busy, ping).status == 429;
        }

        UPDRAFT_COMPARE(refused, 5);
        UPDRAFT_COMPARE(bench.c.post(other, ping).status, 200);
        bench.s.clock += 1;
        UPDRAFT_COMPARE(bench.c.post(busy, ping).status, 200);
    }

    // Every tool with every key: what the list shows is what can be called, and neither is more than role and key
    // allow.
    void whatEachKeyMayDo()
    {
        Bench bench;
        for (const auto& [role, session] :
             { std::pair{ Role::Viewer, bench.viewer }, { Role::Operator, bench.op }, { Role::Admin, bench.admin } })
        {
            for (const char* scopes :
                 { "read", "read private", "read change", "read private change", "read private change approve" })
            {
                const Json asked = words(scopes);
                bool grantable = true;
                std::set<std::string> has;

                for (const Json& one : asked.array())
                {
                    grantable =
                        grantable && accounts::Roles::covers(role, KeyScopes::least(*KeyScopes::parse(one.asString())));
                    has.insert(one.asString());
                }

                const auto made = bench.s.call("POST", "/admin/access-keys", session,
                                               Json()
                                                   .set("password", AccountsServer::kPassword)
                                                   .set("name", scopes)
                                                   .set("scopes", asked)
                                                   .set("days", 1));

                REQUIRE_MESSAGE((made.status == (grantable ? 200 : 400)), (std::string(scopes) + made.text));

                if (!grantable)
                {
                    continue;
                }

                hasItsToolsOnly(bench, made.body["key"].asString(), role, has, scopes);
            }
        }
    }

    void aKeyIsNeverMoreThanItsOwner()
    {
        Bench bench;
        const std::string id = bench.s.server().accounts().store().byName("admin")->id;
        const std::string key = bench.c.key(bench.admin, "read private change approve");

        REQUIRE(bench.c.tools(key).contains("change_policy"));
        bench.s.add("boss", Role::Admin);

        const std::string boss = bench.s.token("boss");

        bench.s.enrol(boss);
        UPDRAFT_COMPARE(bench.s.call("PUT", "/admin/accounts/" + id, boss, Json().set("role", "viewer")).status, 200);

        const auto left = bench.c.tools(key);

        REQUIRE((!left.contains("change_policy") && !left.contains("set_rule") && !left.contains("get_audit_log")));
        UPDRAFT_COMPARE(bench.s.call("PUT", "/admin/accounts/" + id, boss, Json().set("enabled", false)).status, 200);
        UPDRAFT_COMPARE(bench.c.post(key, json(R"({"jsonrpc":"2.0","id":1,"method":"ping"})")).status, 401);
    }

    void keysEnd()
    {
        Bench bench;
        const Json ping = json(R"({"jsonrpc":"2.0","id":1,"method":"ping"})");

        const auto works = [&](const std::string& key)
        {
            return bench.c.post(key, ping).status == 200;
        };

        const std::string day = bench.c.key(bench.op, "read", "a day", 1);
        const std::string month = bench.c.key(bench.op, "read", "a month", 30);
        const std::string gone = bench.c.key(bench.op, "read", "gone", 30);

        const auto list = [&](const std::string& who)
        {
            return bench.s.call("GET", "/admin/access-keys", who).body["keys"];
        };

        REQUIRE((list(bench.op).size() == 3 && list(bench.viewer).size() == 0 && list(bench.admin).size() == 3 &&
                 bench.s.call("GET", "/admin/access-keys", bench.op).text.find(month) == std::string::npos));

        const Json mine = list(bench.op);
        for (const Json& k : mine.array())
        {
            if (k["name"].asString() != "gone")
            {
                continue;
            }

            UPDRAFT_COMPARE(bench.s.call("DELETE", "/admin/access-keys/" + k["id"].asString(), bench.viewer).status,
                            404);
            UPDRAFT_COMPARE(bench.s.call("DELETE", "/admin/access-keys/" + k["id"].asString(), bench.op).status, 200);
        }

        REQUIRE((!works(gone) && works(day) && works(month)));
        bench.s.clock += 24 * 3600;
        REQUIRE((!works(day) && works(month)));

        // one switch for all of them
        bench.s.clock += 1;

        const std::string admin = bench.s.token("admin");

        UPDRAFT_COMPARE(bench.s.call("PUT", "/admin/settings", admin, Json().set("access_keys", false)).status, 200);
        REQUIRE(!works(month));
        UPDRAFT_COMPARE(bench.s.call("PUT", "/admin/settings", admin, Json().set("access_keys", true)).status, 200);
        REQUIRE(works(month));

        // a new password ends what the old one made
        const std::string op = bench.s.token("operator");

        UPDRAFT_COMPARE(bench.s
                            .call("POST", "/admin/session/password", op,
                                  Json().set("current", AccountsServer::kPassword).set("new", "another made up one"))
                            .status,
                        200);
        REQUIRE(!works(month));
    }

    void whatMakingAKeyRefuses()
    {
        Bench bench;

        const auto make = [&](Json body, const std::string& who)
        {
            return bench.s.call("POST", "/admin/access-keys", who,
                                body.contains("password") ? body : body.set("password", AccountsServer::kPassword));
        };

        const Json good = Json().set("name", "one").set("scopes", words("read")).set("days", 5);

        UPDRAFT_COMPARE(make(good, bench.op).status, 200);
        UPDRAFT_COMPARE(make(good, bench.op).status, 400); // the name again
        UPDRAFT_COMPARE(make(Json(good).set("name", "two").set("password", "wrong"), bench.op).status, 403);

        for (const auto& [field, value] :
             std::vector<std::pair<const char*, Json>>
             {
                 { "name", "" },
                 { "name", "a\nb" },
                 { "days", 0 },
                 { "days", 367 },
                 { "days", 1.5 },
                 { "days", "5" },
                 { "scopes", Json(Json::Array{}) },
                 { "scopes", words("change") },
                 { "scopes", words("read all") },
                 { "scopes", words("read approve") }
             })
        {
            REQUIRE_MESSAGE(make(Json(good).set("name", "other").set(field, value), bench.op).status == 400, field);
        }

        UPDRAFT_COMPARE(bench.s.call("POST", "/admin/access-keys", "shared", good).status, 403);
    }

    void readsTheFleet()
    {
        Bench bench;

        bench.machine();
        bench.machine("ffffeeeeddddccccbbbbaaaa99998888", 500);

        const std::string key = bench.c.key(bench.viewer, "read");
        const Json all = bench.c.good(key, "list_machines", json(R"({"fields":["id","label"],"limit":1})"));

        REQUIRE_MESSAGE((all["machines"].size() == 1 && all["total_entries"].asInt() == 2 &&
                         all["next_offset"].asInt() == 1 && all["machines"][0].size() == 2),
                        all.dump());
        REQUIRE(!bench.c.good(key, "list_machines", json(R"({"offset":1})")).contains("next_offset"));

        const Json low = bench.c.good(key, "list_machines", json(R"({"where":"disk.free < 10 GB"})"));

        REQUIRE((low["machines"].size() == 1 && low["machines"][0]["id"].asString() == AccountsServer::kMachine));
        REQUIRE(bench.c.call(key, "list_machines", json(R"({"where":"dsk.free < 10"})")).failure.find("dsk") !=
                std::string::npos);
        UPDRAFT_COMPARE(
            bench.c.good(key, "get_machine", Json().set("machine", AccountsServer::kMachine))["id"].asString(),
            std::string(AccountsServer::kMachine));

        for (const char* path : { "../accounts", "x/installs", "", ".." })
        {
            REQUIRE(!bench.c.call(key, "get_machine", Json().set("machine", path)).failure.empty());
        }

        REQUIRE(bench.c.good(key, "get_rule_language")["text"].asString().find("disk") != std::string::npos);
        REQUIRE(bench.c.good(key, "get_settings_reference")["settings"].size() > 20);

        const Json none = bench.c.good(key, "get_policy");

        REQUIRE((none["policy"].isNull() && none["base"].asString().empty()));
    }

    // One entry of a list changes, the others stay, and never over what somebody else did meanwhile.
    void changesOneRuleAtATime()
    {
        Bench bench;

        bench.machine();

        const std::string full = bench.c.key(bench.op, "read private change");
        const std::string blind = bench.c.key(bench.op, "read change", "blind");

        const auto revision = [&](const std::string& key)
        {
            return bench.c.good(key, "list_rules")["revision"];
        };

        const Json first = revision(full);
        const Json made = bench.c.good(full, "set_rule",
                                       Json()
                                           .set("text", "rule disk \"Room\": disk.free >= 10 GB")
                                           .set("revision", first)
                                           .set("fix", json(R"({"interpreter":"sh","script":"echo secret-script"})")));

        REQUIRE(made["revision"] == revision(full));
        REQUIRE(revision(blind) == revision(full)); // though it isn't shown the script
        REQUIRE(bench.c.good(blind, "list_rules").dump().find("secret-script") == std::string::npos);
        REQUIRE(bench.c.good(full, "list_rules").dump().find("secret-script") != std::string::npos);
        REQUIRE(
            bench.c.call(full, "set_rule", Json().set("text", "rule other: disk.free >= 1 GB").set("revision", first))
                .failure.find("Someone else") != std::string::npos);
        bench.c.good(blind, "set_rule",
                     Json().set("text", "rule other: disk.free >= 1 GB").set("revision", revision(blind)));

        const Json next = bench.c.good(
            blind, "set_rule",
            Json().set("text", "rule disk \"More room\": disk.free >= 20 GB").set("revision", revision(blind)));

        REQUIRE(next["revision"] == revision(full));

        const Json rules = bench.s.call("GET", "/admin/rules", bench.op).body["rules"];

        REQUIRE((rules.size() == 2 && rules[0]["title"].asString() == "More room" &&
                 rules[0]["fix"]["script"].asString() == "echo secret-script" && rules[1]["id"].asString() == "other"));

        for (const char* bad : { "nonsense", "rule a: disk.free >= 1 GB\nrule b: disk.free >= 1 GB", "" })
        {
            REQUIRE(!bench.c.call(full, "set_rule", Json().set("text", bad).set("revision", revision(full)))
                         .failure.empty());
        }

        bench.c.good(
            full, "set_rule",
            Json().set("text", "rule disk: disk.free >= 20 GB").set("revision", revision(full)).set("fix", Json()));
        REQUIRE(!bench.s.call("GET", "/admin/rules", bench.op).body["rules"][0].contains("fix"));
        bench.c.good(full, "remove_rule", Json().set("id", "other").set("revision", revision(full)));
        REQUIRE(!bench.c.call(full, "remove_rule", Json().set("id", "other").set("revision", revision(full)))
                     .failure.empty());
        UPDRAFT_COMPARE(bench.s.call("GET", "/admin/rules", bench.op).body["rules"].size(), std::size_t(1));

        const std::string record = bench.s.call("GET", "/admin/audit?limit=200", bench.op).text;

        REQUIRE((record.find("operator via key laptop") != std::string::npos &&
                 record.find("operator via key blind") != std::string::npos &&
                 record.find("updraft_key_") == std::string::npos));
    }

    void sortsAndTags()
    {
        Bench bench;

        bench.machine();

        const std::string key = bench.c.key(bench.admin, "read private change approve");
        const Json id = AccountsServer::kMachine;
        const Json machines = Json(Json::Array{ id });

        bench.c.good(key, "tag_machines", Json().set("machines", machines).set("add", words("lab old")));
        bench.c.good(key, "set_machine_about",
                     Json().set("machine", id).set("remove", words("old")).set("note", "In the corner"));

        const Json good = bench.c.good(key, "get_machine", Json().set("machine", id));

        REQUIRE_MESSAGE((good["tags"].size() == 1 && good.dump().find("In the corner") != std::string::npos),
                        good.dump());

        const std::size_t before = bench.c.good(key, "list_categories")["categories"].size();

        bench.c.good(key, "set_category",
                     json(R"({"id":"floor","name":"Floor","values":[{"id":"one","name":"First"}]})")
                         .set("revision", bench.c.good(key, "list_categories")["revision"]));
        UPDRAFT_COMPARE(bench.c.good(key, "list_categories")["categories"].size(), before + 1);
        bench.c.good(key, "set_machine_categories",
                     Json().set("machines", machines).set("set", Json().set("floor", "one")));
        REQUIRE(!bench.c
                     .call(key, "remove_category",
                           Json().set("id", "floor").set("revision", bench.c.good(key, "list_categories")["revision"]))
                     .failure.empty());
        bench.c.good(key, "set_smart_group",
                     json(R"({"id":"full","name":"Full","where":"disk.free < 10 GB"})")
                         .set("revision", bench.c.good(key, "list_smart_groups")["revision"]));

        const Json reach = bench.c.good(key, "preview_assignment", json(R"({"target":{"smart":["full"]}})"));

        REQUIRE((reach["machines"].size() == 1 && reach["undetermined"].asInt() == 0));
        bench.c.good(key, "remove_smart_group",
                     Json().set("id", "full").set("revision", bench.c.good(key, "list_smart_groups")["revision"]));

        const Json groups = bench.c.good(key, "list_smart_groups");

        REQUIRE((groups["groups"].size() == 0 && groups["total_entries"].asInt() == 0));
    }

    // A key can change when there is an alert, never who hears of it.
    void alertsStayWhereTheyGo()
    {
        Bench bench;
        const std::string key = bench.c.key(bench.admin, "read private change");
        const Json was = bench.s.call("GET", "/admin/alerts/settings", bench.admin).body["settings"];
        const Json hook = Json(was).set(
            "webhook",
            json(R"({"on":true,"url":"https://hooks.example.com/x","secret":"made-up-secret-of-the-hook"})"));
        Json sent = Json::Object{};

        for (const auto& [name, value] : hook.object())
        {
            sent.set(name, value);
        }

        const auto saved = bench.s.call("PUT", "/admin/alerts/settings", bench.admin, sent);

        REQUIRE_MESSAGE(saved.status == 200, saved.text);
        bench.c.good(
            key, "set_alert_limits",
            json(R"({"contact":{"on":true,"minutes":90,"tag":""},"quiet":{"on":true,"from":"22:00","to":"06:00"}})"));

        const Json now = bench.c.good(key, "get_alert_settings")["settings"];

        REQUIRE_MESSAGE((now["contact"]["minutes"].asInt() == 90 &&
                         now["webhook"]["url"].asString() == "https://hooks.example.com/x" &&
                         now["webhook"]["secret_set"].asBool()),
                        now.dump());
        REQUIRE(now.dump().find("made-up-secret-of-the-hook") == std::string::npos);

        // nor does a change tell what the key may not read
        const std::string blind = bench.c.key(bench.admin, "read change", "blind");

        REQUIRE(!bench.c.call(blind, "get_alert_settings").failure.empty());

        const Json said = bench.c.good(blind, "set_alert_limits", json(R"({"help":true})"));

        REQUIRE_MESSAGE((said["settings"]["help"].asBool() && said["settings"]["contact"]["minutes"].asInt() == 90 &&
                         said.size() == 1 && said["settings"].size() == 6 &&
                         said.dump().find("hooks.example.com") == std::string::npos),
                        said.dump());

        for (const char* part : { "webhook", "mail" })
        {
            REQUIRE(bench.c.call(key, "set_alert_limits", Json().set(part, Json::Object{}))
                        .failure.find("unknown argument") != std::string::npos);
        }

        REQUIRE(!bench.c.call(key, "set_alert_limits").failure.empty());
    }

    // The server signs for a key only when an admin said so while making it.
    void theServerApprovesForAKeyThatMay()
    {
        test::ApprovalBench bench;
        bench.s->options().mcp = true;

        bench.admit();
        bench.s->options().mcp = true;

        std::string session = bench.admin;

        bench.s->stop();
        bench.s->start();

        const Client client
        {
            *bench.s
        };

        const auto result = bench.change(test::ApprovalBench::promote("1.0.0"));

        REQUIRE_MESSAGE(result.status == 200, result.text);

        const std::string signs = client.key(session, "read private change approve", "signs");
        const std::string not_ = client.key(session, "read private change", "not");
        const Json policy = client.good(signs, "get_policy");

        UPDRAFT_COMPARE(policy["base"].asString(), bench.base());

        const Json change = Json().set("base", policy["base"]).set("changes", test::ApprovalBench::promote("1.1.0"));

        REQUIRE(!client.call(not_, "change_policy", change).failure.empty());
        UPDRAFT_COMPARE(bench.base(), policy["base"].asString());

        const Json done = client.good(signs, "change_policy", change);

        REQUIRE((done["base"].asString() == bench.base() && !done.contains("file") && bench.machineSays().empty()));
        REQUIRE(!client.call(signs, "change_policy", change).failure.empty()); // it goes by an older one
        REQUIRE(bench.recorded("policy-signed", "ada via key signs"));
        REQUIRE(
            client
                .call(signs, "change_catalog",
                      Json().set("base", "").set("changes", json(R"([{"do":"grant","text":"x","signatures":"y"}])")))
                .failure.find("person") != std::string::npos);
        client.good(signs, "change_machine_settings",
                    json(R"({"scope":"fleet","name":"","set":{"check_interval_minutes":30}})"));
        REQUIRE(client.good(signs, "list_settings")["layers"].size() == 1);

        const std::string blind = client.key(session, "read approve", "blind");

        REQUIRE(!client.call(blind, "list_settings").failure.empty());

        const Json told = client.good(blind, "change_machine_settings",
                                      json(R"({"scope":"fleet","name":"","set":{"report.telemetry":true}})"));

        REQUIRE_MESSAGE((told["changed"].size() == 1 && told.contains("waiting") &&
                         told.dump().find("check_interval_minutes") == std::string::npos),
                        told.dump());
        REQUIRE(!client
                     .call(not_, "change_machine_settings",
                           json(R"({"scope":"fleet","name":"","set":{"check_interval_minutes":31}})"))
                     .failure.empty());
    }

    // An AI proposes; whatever it says, nothing gets to a machine from here.
    void draftsWaitForAPerson()
    {
        Bench bench;

        bench.machine();

        const std::string key = bench.c.key(bench.op, "read change");
        const std::string reads = bench.c.key(bench.op, "read private", "reads");
        const Json here = Json(Json::Array{ Json(AccountsServer::kMachine) });
        const Json made = bench.c.good(key, "draft_script",
                                       Json()
                                           .set("interpreter", "sh")
                                           .set("body", "echo made-up-script")
                                           .set("reason", "The disk is full")
                                           .set("machines", here)
                                           .set("timeout_sec", 60));
        const std::string id = made["id"].asString();

        UPDRAFT_COMPARE(bench.c.good(key, "get_draft", Json().set("draft", id))["state"].asString(),
                        std::string("waiting"));
        REQUIRE(bench.c.good(key, "get_draft", Json().set("draft", id)).dump().find("made-up-script") ==
                std::string::npos);
        REQUIRE(!bench.c.call(key, "list_drafts").failure.empty()); // the script is for `private`

        const Json all = bench.c.good(reads, "list_drafts")["drafts"];

        REQUIRE_MESSAGE((all.size() == 1 && all[0]["by"].asString() == "operator via key laptop" &&
                         all[0]["reason"].asString() == "The disk is full"),
                        all.dump());

        std::string why;
        const auto draft = fleet::CommandDraft::open(all[0]["payload"].asString(), &why);

        REQUIRE_MESSAGE((draft && draft->script.body == "echo made-up-script" && draft->script.timeoutSec == 60 &&
                         draft->machines == std::vector<std::string>{ AccountsServer::kMachine }),
                        why);
        UPDRAFT_COMPARE(bench.s.call("GET", "/admin/commands", bench.op).body["commands"].size(), std::size_t(0));

        // one of each other kind
        const Json base = Json().set("reason", "why").set("machines", here);

        for (
            const auto& [tool, more] : std::vector<std::pair<const char*, const char*>>
            {
                { "draft_install", R"({"product":"acme-app","version":"2.1.0"})" },
                { "draft_rollback", R"({"product":"acme-app"})" },
                { "draft_uninstall", R"({"product":"acme-app"})" },
                { "draft_packages", R"({"op":"install","packages":[{"name":"curl"}]})" },
                { "draft_packages", R"({"op":"refresh"})" },
                { "draft_vm", R"({"op":"start","names":["web"]})" },
                { "draft_message", R"({"title":"Hello","text":"The network is slow today."})" },
                { "draft_action", R"({"what":"check-now"})" },
                { "draft_action", R"({"what":"restart"})" },
                {
                    "draft_fetch",
                    R"({"name":"a.iso","url":"https://example.com/a.iso","sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef","size":5})"
                }
            })
        {
            Json otherBase = base;

            for (const auto& [n, v] : json(more).object())
            {
                otherBase.set(n, v);
            }

            REQUIRE(!bench.c.good(key, tool, otherBase)["id"].asString().empty());
        }

        // what is no draft
        const Json install = Json(base).set("product", "acme-app").set("version", "2.1.0");

        REQUIRE(!bench.c.call(key, "draft_install", Json(install).set("version", "new")).failure.empty());
        REQUIRE(!bench.c
                     .call(key, "draft_install",
                           Json().set("reason", "why").set("product", "acme-app").set("version", "2.1.0"))
                     .failure.empty()); // for nobody
        REQUIRE(!bench.c.call(key, "draft_install", Json(install).set("reason", " ")).failure.empty());

        const auto post = [&](const char* command)
        {
            return bench.s.call("POST", "/admin/drafts", bench.op,
                                Json().set("reason", "why").set("command", json(command)));
        };

        for (const char* no :
             {
                 R"({"action":"terminal","terminal":{},"all":true})", R"({"action":"local-account","all":true})",
                 R"({"action":"vm","vms":[{"op":"delete","name":"web"}],"all":true})",
                 R"({"action":"vm","vms":[{"op":"revert","name":"web","snapshot":"one"}],"all":true})",
                 R"({"action":"check-now","all":true,"account":"alex"})",
                 R"({"action":"check-now","all":true,"serial":7})", R"({"action":"nonsense","all":true})", R"({})"
             })
        {
            REQUIRE_MESSAGE(post(no).status == 400, no);
        }

        UPDRAFT_COMPARE(bench.s.call("POST", "/admin/drafts", bench.viewer, Json()).status, 403);

        // decided once, by a person, and the script is gone
        UPDRAFT_COMPARE(
            bench.s.call("POST", "/admin/drafts/" + id + "/sent", bench.op, Json().set("command", "made-up")).status,
            400);
        UPDRAFT_COMPARE(bench.s.call("POST", "/admin/drafts/" + id + "/decline", bench.viewer, Json()).status, 403);
        UPDRAFT_COMPARE(bench.s.call("POST", "/admin/drafts/" + id + "/decline", bench.op, Json()).status, 200);
        UPDRAFT_COMPARE(bench.s.call("POST", "/admin/drafts/" + id + "/decline", bench.op, Json()).status, 404);
        UPDRAFT_COMPARE(bench.c.good(key, "get_draft", Json().set("draft", id))["state"].asString(),
                        std::string("declined"));
        REQUIRE(bench.s.call("GET", "/admin/drafts", bench.op).text.find("made-up-script") == std::string::npos);
        REQUIRE(!bench.c.call(key, "get_draft", Json().set("draft", "draft-0")).failure.empty());

        const std::string record = bench.s.call("GET", "/admin/audit?limit=200", bench.op).text;

        REQUIRE((record.find("draft-made") != std::string::npos && record.find("draft-declined") != std::string::npos &&
                 record.find("made-up-script") == std::string::npos));
    }

    void draftsFromTheCommandLine()
    {
        Bench bench;

        bench.machine();

        test::TempDir dir;

        const auto at = [&](const char* name)
        {
            return dir.path() + "/" + name;
        };

        test::TestFleet fleet;
        const std::string pat = fleet.person("pat", { "command:install" });
        const std::string kim = fleet.person("kim", { "command:check-now" });
        for (const auto& [file, text] :
             std::vector<std::pair<const char*, std::string>>
             {
                 { "pat.key", base::Crypto::toBase64(pat) },
                 { "kim.key", base::Crypto::toBase64(kim) },
                 { "root.pem", fleet.root.front().pem() },
                 { "trust.json", fleet.json() },
                 { "trust.json.sig", fleet.sig() }
             })
        {
            REQUIRE(base::Fs::writeFileAtomic(at(file), text, base::Fs::Access::Private, nullptr));
        }

        std::string said;
        std::string answer; // what the person at the terminal types

        const auto run = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(), { "fleet", "drafts" });
            args.insert(args.end(),
            {
                "--server", bench.s.base(), "--token-file", ::updraft::test::tokenFile(bench.op), "--root",
                at("root.pem"), "--trust", at("trust.json")
            });

            const auto result = test::Answered::run(UPDRAFTCTL_EXE, args, answer);

            said = result.output + result.errorOutput;
            return result.exitCode;
        };

        const auto has = [&](const char* text)
        {
            return base::Text::contains(said, text);
        };

        const auto draft = [&](const char* command)
        {
            const auto otherAnswer = bench.s.call("POST", "/admin/drafts", bench.op,
                                                  Json().set("reason", "why\x1b[2J").set("command", json(command)));

            REQUIRE_MESSAGE(otherAnswer.status == 200, otherAnswer.text);
            return otherAnswer.body["id"].asString();
        };

        const auto state = [&](const std::string& id)
        {
            return bench.s.call("GET", "/admin/drafts/" + id, bench.op).body["state"].asString();
        };

        const std::string install = draft(R"({"action":"install","product":"acme-app","version":"2.1.0","all":true})");
        const std::string script = draft(
            R"({"action":"run-script","script":{"interpreter":"sh","body":"echo one\nQueued by nobody\u001b[2J\n"},"all":true})");

        REQUIRE_MESSAGE((run({}) == 0 && has("acme-app") == false && has(install.c_str()) && has("Every machine")),
                        said);
        REQUIRE_MESSAGE((run({ "show", script }) == 0 && has("  | Queued by nobody<U+001B>") &&
                         said.find('\x1b') == std::string::npos),
                        said);
        UPDRAFT_COMPARE(run({ "approve", install, "--key", at("pat.key"), "--yes" }),
                        2); // what it says is the server's word: nobody approves it unread
        UPDRAFT_COMPARE(run({ "approve", install, "--key", at("kim.key") }), 1); // no right to it
        UPDRAFT_COMPARE(run({ "approve", install, "--key", at("pat.key") }), 1); // nobody said yes
        UPDRAFT_COMPARE(state(install), std::string("waiting"));
        answer = "yes\n";
        UPDRAFT_COMPARE(run({ "approve", install, "--key", at("kim.key") }), 1);
        REQUIRE_MESSAGE(run({ "approve", install, "--key", at("pat.key") }) == 0, said);

        const Json commands = bench.s.call("GET", "/admin/commands", bench.op).body["commands"];

        REQUIRE_MESSAGE((commands.size() == 1 && commands[0]["product"].asString() == "acme-app"), commands.dump());
        UPDRAFT_COMPARE(state(install), std::string("sent"));
        UPDRAFT_COMPARE(run({ "approve", install, "--key", at("pat.key") }), 1); // once
        REQUIRE_MESSAGE(run({ "deny", script, "--yes" }) == 0, said);
        UPDRAFT_COMPARE(state(script), std::string("declined"));
        UPDRAFT_COMPARE(run({ "approve" }), 2);
    }

    void draftsAreForgotten()
    {
        std::string why;
        std::string id;
        const auto db = db::Database::open("sqlite://:memory:", &why);

        REQUIRE_MESSAGE(db, why);

        const CommandDrafts drafts(*db);

        REQUIRE(drafts.createTables(&why));

        const auto now = base::Time::now();
        const Json one = json(
            R"({"reason":"why","command":{"action":"run-script","all":true,"script":{"interpreter":"sh","body":"echo made-up-script"}}})");

        UPDRAFT_COMPARE(drafts.add(one, "alex", now, &id), std::string());

        const auto later = now + std::chrono::days(CommandDrafts::kDays);

        UPDRAFT_COMPARE((*drafts.state(id, later))["state"].asString(), std::string("expired"));
        UPDRAFT_COMPARE(db->queryRow("SELECT payload FROM command_drafts")->text(0), std::string());
        REQUIRE(!drafts.deny(id, later));
        REQUIRE(!drafts.state(id, later + std::chrono::days(CommandDrafts::kKeptDays)));

        for (int i = 0; i < CommandDrafts::kMaxWaiting; ++i)
        {
            REQUIRE(drafts.add(one, "alex", now, &id).empty());
        }

        REQUIRE(!drafts.add(one, "alex", now, &id).empty());
    }

    void longAnswersSayWhatIsMissing()
    {
        Json many = Json::Array{};

        for (int i = 0; i < 400; ++i)
        {
            many.push(Json().set("id", i).set("text", std::string(1000, 'x')));
        }

        const Json page = McpAnswer::fit(Json().set("rows", many), "rows", json(R"({"limit":300,"offset":50})"));

        REQUIRE((page.dump().size() <= McpAnswer::kMost && page["rows"].size() > 20 &&
                 page["rows"][0]["id"].asInt() == 50 && page["total_entries"].asInt() == 400));
        UPDRAFT_COMPARE(page["next_offset"].asInt(), std::int64_t(50 + page["rows"].size()));
        UPDRAFT_COMPARE(page["shortened"][0]["where"].asString(), std::string("rows"));

        const Json nested =
            McpAnswer::fit(Json().set("software", Json().set("packages", many)).set("name", "x"), {}, Json::Object{});

        REQUIRE((nested["name"].asString() == "x" &&
                 nested["shortened"][0]["where"].asString() == "software.packages" &&
                 nested["shortened"][0]["of"].asInt() == 400));

        Json chunks = Json::Array{};

        for (int i = 1; i <= 10; ++i)
        {
            chunks.push(Json().set("seq", i).set("data", std::string(16'000, 'a')));
        }

        const Json output =
            McpAnswer::fit(Json().set("chunks", chunks).set("next", 10).set("more", false), {}, Json::Object{});

        REQUIRE((output["more"].asBool() && output["next"].asInt() == std::int64_t(output["chunks"].size()) &&
                 output["chunks"].size() >= 2));

        std::string umlauts;

        for (int i = 0; i < 50'000; ++i)
        {
            umlauts += "\xc3\xa4";
        }

        const Json text = McpAnswer::fit(Json().set("text", umlauts), {}, Json::Object{});

        REQUIRE((Json::parse(text.dump()) && text.dump().size() <= McpAnswer::kMost &&
                 text["shortened"][0]["where"].asString() == "text"));

        Json wide = Json::Object{};

        for (int i = 0; i < 20'000; ++i)
        {
            wide.set("k" + std::to_string(i), i);
        }

        REQUIRE(McpAnswer::fit(wide, {}, Json::Object{})["too_large"].asBool());
        UPDRAFT_COMPARE(McpAnswer::fit(json(R"({"a":[1]})"), {}, Json::Object{}).dump(), std::string(R"({"a":[1]})"));
    }
};

UPDRAFT_CASE(TstMcpServer, everyEndpointIsAToolOrLeftOut)
UPDRAFT_CASE(TstMcpServer, everyToolIsWellDescribed)
UPDRAFT_CASE(TstMcpServer, whoGetsIn)
UPDRAFT_CASE(TstMcpServer, aKeyThatAsksTooOftenWaits)
UPDRAFT_CASE(TstMcpServer, whatEachKeyMayDo)
UPDRAFT_CASE(TstMcpServer, aKeyIsNeverMoreThanItsOwner)
UPDRAFT_CASE(TstMcpServer, keysEnd)
UPDRAFT_CASE(TstMcpServer, whatMakingAKeyRefuses)
UPDRAFT_CASE(TstMcpServer, readsTheFleet)
UPDRAFT_CASE(TstMcpServer, changesOneRuleAtATime)
UPDRAFT_CASE(TstMcpServer, sortsAndTags)
UPDRAFT_CASE(TstMcpServer, alertsStayWhereTheyGo)
UPDRAFT_CASE(TstMcpServer, theServerApprovesForAKeyThatMay)
UPDRAFT_CASE(TstMcpServer, draftsWaitForAPerson)
UPDRAFT_CASE(TstMcpServer, draftsFromTheCommandLine)
UPDRAFT_CASE(TstMcpServer, draftsAreForgotten)
UPDRAFT_CASE(TstMcpServer, longAnswersSayWhatIsMissing)
