// Commands that no person signs: who may ask for one, what the server signs, what a real machine makes of it, and that
// Stop means stop.
#include "../../apps/updraft-fleet-server/AutomationApprover.h"
#include "OldBench.h"
#include "OldPc.h"
#include "OrdersBench.h"
#include "support/TestUtil.h"
#include "updraft/base/Process.h"
#include "updraft/certs/MachineVouch.h"
#include "updraft/model/MachineName.h"
#include "updraft/sealed_script/ScriptSealer.h"

using namespace updraft;
using accounts::Role;
using base::Fs;
using base::Json;
using base::Text;
using base::Time;
using legacy::Cli;
using test::OldPc;

class TstAutomationApprover
{
    static constexpr const char* kStranger = "8899aabbccddeeff";
    static constexpr const char* kSaid = "all quiet\r\n";

    static Json json(const std::string& text)
    {
        std::string why;
        const auto j = Json::parse(text, &why);
        REQUIRE_MESSAGE(j, (why + text));
        return *j;
    }

    // A fleet whose server has automation for one real machine, which a person vouched for, and an admin's access key
    // that may use it.
    struct Bench : test::OrdersBench
    {
        OldPc pc;
        std::string eve;
        std::string key;
        int ran = 0;

        explicit Bench(bool ownerTakesThem = true, bool vouched = true)
            : pc(*this, "OLDPC", code(), settings(ownerTakesThem))
        {
            Json config = json(*Fs::readFile(pc.folder + "/config.jsn", 1 << 20));
            config.set("report", Json(config["report"]).set("identify", true)); // the server knows its name
            REQUIRE(Fs::writeFileAtomic(pc.folder + "/config.jsn", config.dump()));
            REQUIRE_MESSAGE(pc.run() == Cli::Ok, pc.error);
            machine = OldBench::machine().machine;

            if (vouched)
            {
                vouch();
            }

            pc.m.onRun = [this](const legacy::RunRequest& r)
            {
                ++ran;
                REQUIRE(Fs::writeFileAtomic(r.output, kSaid));
            };

            automateAs = "bot";
            mcp = true;
            again();
            s->add("eve", Role::Admin);
            eve = s->token("eve");
            s->enrol(eve);
            key = accessKey("read private change run");
        }

        void again() // at the address that the machine knows
        {
            oldClientsPort = s->server().oldClientsPort();
            open();
        }

        static Json settings(bool automation)
        {
            return Json()
                .set("scripts", Json().set("enabled", true).set("interpreters", Json(Json::Array{ "cmd" })))
                .set("automation", Json().set("enabled", automation));
        }

        Json listed()
        {
            const Json all = s->call("GET", "/admin/machines", admin).body;
            for (const Json& m : all["machines"].array())
            {
                if (m["id"].asString() == machine)
                {
                    return m;
                }
            }

            return {};
        }

        void vouch()
        {
            const auto m = OldBench::machine();
            const auto mine = certs::Certificate::parse(now().file()->find("sam")->certificates.back().x509, nullptr);
            REQUIRE(mine);
            const auto a =
                post("/admin/machines/" + machine + "/vouch",
                     Json().set("vouch", certs::MachineVouch::make(machine, m.key, MachineName::reported(listed()),
                                                                   *mine, sam, Time::now())));
            REQUIRE_MESSAGE(a.status == 200, a.text);
        }

        std::string accessKey(const std::string& scopes, const std::string& name = "bot")
        {
            Json list = Json::Array{};

            for (const std::string& w : Text::split(scopes, ' '))
            {
                list.push(w);
            }

            const auto a = s->call("POST", "/admin/access-keys", eve,
                                   Json()
                                       .set("password", test::AccountsServer::kPassword)
                                       .set("name", name)
                                       .set("scopes", list)
                                       .set("days", 30));
            REQUIRE_MESSAGE(a.status == 200, a.text);
            return a.body["key"].asString();
        }

        void grant(std::vector<std::string> may =
        {
            "command:run-script", "command:check-now", "command:restart", "command:job"
        },
                   Account::Kind kind = Account::Kind::Automation)
        {
            const auto approveRequest = [&](const certs::RenewalRound& r, certs::TrustEditor& e)
            {
                REQUIRE(r.requests.size() == 1);
                UPDRAFT_COMPARE(r.requests[0].account(), std::string("bot"));
                UPDRAFT_COMPARE(e.add(r.requests[0].request(), { kind, "", may, { machine } }, days(30)),
                                std::string());
            };

            const auto a = atTheRoot(approveRequest);
            REQUIRE_MESSAGE(a.status == 200, a.text);
        }

        struct Said
        {
            std::string failure;
            Json value;
        };

        Said tool(const std::string& name, const Json& arguments, const std::string& with = {})
        {
            s->clock += 2;
            const auto a = s->call("POST", "/mcp", with.empty() ? key : with,
                                   Json()
                                       .set("jsonrpc", "2.0")
                                       .set("id", 1)
                                       .set("method", "tools/call")
                                       .set("params", Json().set("name", name).set("arguments", arguments)));

            if (a.body.contains("error"))
            {
                return { a.body["error"]["message"].asString(), {} };
            }

            const Json& r = a.body["result"];
            REQUIRE_MESSAGE(r.isObject(), a.text);

            if (r["isError"].asBool())
            {
                return { r["content"][0]["text"].asString(), {} };
            }

            return { {}, r["structuredContent"] };
        }

        Json args(const std::string& body = "dir\n", const std::string& on = {}) const
        {
            Json machines = Json::Array{};
            machines.push(on.empty() ? machine : on);
            return Json()
                .set("interpreter", "cmd")
                .set("body", body)
                .set("reason", "to see what is there")
                .set("machines", machines);
        }

        std::string runs(const Json& a)
        {
            const auto r = tool("run_script", a);
            REQUIRE_MESSAGE(r.failure.empty(), r.failure);
            return r.value["id"].asString();
        }

        std::size_t queued() { return s->call("GET", "/admin/commands", admin).body["commands"].size(); }

        Json automation() { return s->call("GET", "/admin/automation", admin).body["automation"]; }
    };

    static void refuses(Bench& b, const std::string& tool, const Json& args, const std::string& because)
    {
        const std::size_t before = b.queued();
        const auto r = b.tool(tool, args);
        REQUIRE_MESSAGE(Text::contains(r.failure, because), ("'" + r.failure + "' instead of " + because));
        UPDRAFT_COMPARE(b.queued(), before);
    }

public:
    void aScriptRunsAndItsOutputIsRead()
    {
        Bench b;
        refuses(b, "run_script", b.args(), "it has no certificate");
        b.grant();
        UPDRAFT_COMPARE(b.automation()["problem"].asString(), std::string());
        const std::string id = b.runs(b.args());
        REQUIRE_MESSAGE(b.pc.run() == Cli::Ok, b.pc.error);
        UPDRAFT_COMPARE(b.ran, 1);
        UPDRAFT_COMPARE(b.result(id), std::string("applied"));

        const Json where = Json().set("command", id).set("machine", b.machine);
        const auto all = b.tool("get_automatic_output", where);
        REQUIRE_MESSAGE(all.failure.empty(), all.failure);
        UPDRAFT_COMPARE(test::OrdersBench::text(all.value), std::string(kSaid));
        UPDRAFT_COMPARE(all.value["sealed"].asString(), std::string("opened"));
        // Asked again for what comes after the end: nothing is missing, and that doesn't depend on who asked before.
        const auto after = b.tool("get_automatic_output", Json(where).set("after", all.value["next"]));
        UPDRAFT_COMPARE(after.value["chunks"].size(), std::size_t(0));
        UPDRAFT_COMPARE(after.value["sealed"].asString(), std::string("opened"));

        // So does whoever reads it with updraftctl: with the output alone, and among all results.
        for (const std::vector<std::string>& ask :
             {
                 std::vector<std::string>{ "fleet", "output", "--command", id, "--machine", b.machine },
                 { "fleet", "results", id }
             })
        {
            std::vector<std::string> args = ask;
            args.insert(args.end(),
            {
                "--server", b.s->base(), "--token-file", ::updraft::test::tokenFile(b.admin), "--root", b.rootFile
            });
            const auto r = base::Process::run(UPDRAFTCTL_EXE, args);
            REQUIRE_MESSAGE(Text::contains(r.output, "all quiet"), (r.output + r.errorOutput));
        }

        // Everybody sees that no person signed it, and those who may read scripts see who asked, why, and what ran.
        const Json listed = b.s->call("GET", "/admin/commands", b.admin).body["commands"][0];
        UPDRAFT_COMPARE(listed["automatic"]["reason"].asString(), std::string("to see what is there"));
        REQUIRE(Text::contains(listed["automatic"]["by"].asString(), "eve"));
        b.s->add("vic", Role::Viewer);
        const Json seen = b.s->call("GET", "/admin/commands", b.s->token("vic")).body["commands"][0];
        REQUIRE((seen["automatic"].isObject() && seen["automatic"].size() == 0));
        const auto told = [&](const std::string& scopes)
        {
            return b.tool("list_commands", Json(Json::Object{}), b.accessKey(scopes, scopes))
                .value["commands"][0]["automatic"];
        };

        const Json little = told("read"); // a key made for reading is told no more than a viewer
        REQUIRE((little.isObject() && little.size() == 0));
        UPDRAFT_COMPARE(told("read private")["reason"].asString(), std::string("to see what is there"));
        REQUIRE(b.recorded("automation-ran", "to see what is there"));
        const Json sent = b.s->call("GET", "/admin/commands/" + id + "/script", b.admin).body;
        fleet::Command c;
        c.id = id;
        c.account = "bot";
        c.sealedScript = base::Crypto::fromBase64Up(sent["sealed"].asString(), 1 << 20).value_or("");
        std::string why;
        const auto read = sealed_script::ScriptSealer::open(c, b.kim, &why);
        REQUIRE_MESSAGE(read, why);
        UPDRAFT_COMPARE(read->body, std::string("dir\n"));
        // The output of a person's command is not opened here.
        const std::string kims = b.send(b.script("ver\n"));
        REQUIRE(!b.tool("get_automatic_output", Json().set("command", kims).set("machine", b.machine)).failure.empty());
    }

    // Many newer commands: its output is found all the same. And neither people nor automation take the room of the
    // other.
    void manyCommandsLaterAndAFullQueue()
    {
        Bench b;
        b.grant();
        const std::string id = b.runs(b.args());
        REQUIRE_MESSAGE(b.pc.run() == Cli::Ok, b.pc.error);
        const auto fill = [&](const std::string& name, int count, bool automatic)
        {
            const auto addCommands = [&]
            {
                auto& db = b.s->server().accounts().store().db();
                for (int i = 0; i < count; ++i)
                {
                    const std::string one = name + std::to_string(i);
                    REQUIRE(db.execute(
                        "INSERT INTO commands(id, serial, received, expires, action, product, version, envelope, targets, account, cosigned, payload_sha256) "
                        "SELECT ?, serial + ?, received, '2020-01-01T00:00:00Z', action, product, version, envelope, targets, ?, 0, payload_sha256 FROM commands WHERE id = ?",
                        { one, std::int64_t(i + 1), name, id }));

                    if (automatic)
                    {
                        REQUIRE(db.execute(
                            "INSERT INTO automatic_commands(command, made, who, reason) VALUES (?, 1, 'eve', 'why')",
                            { one }));
                    }
                }
            };

            b.s->server().exclusively(addCommands);
        };

        fill("auto", CommandQueue::kMaxStored - 1, true);

        for (const std::vector<std::string>& ask :
             {
                 std::vector<std::string>{ "fleet", "output", "--command", id, "--machine", b.machine },
                 { "fleet", "results", id }
             })
        {
            std::vector<std::string> args = ask;
            args.insert(args.end(),
            {
                "--server", b.s->base(), "--token-file", ::updraft::test::tokenFile(b.admin), "--root", b.rootFile
            });
            const auto r = base::Process::run(UPDRAFTCTL_EXE, args);
            REQUIRE_MESSAGE(Text::contains(r.output, "all quiet"), (r.output + r.errorOutput));
        }

        refuses(b, "run_script", b.args(), "keeps as many commands of automation");
        REQUIRE(!b.send(b.script("ver\n")).empty());

        const auto dropCommands = [&]
        {
            REQUIRE(b.s->server().accounts().store().db().execute("DELETE FROM commands WHERE account = 'auto'"));
        };

        b.s->server().exclusively(dropCommands);
        fill("people", CommandQueue::kMaxStored - 1, false);
        b.runs(b.args());
    }

    // Neither a session, nor the shared token, nor a key without the tick.
    void onlyAKeyMadeForItRunsSomething()
    {
        Bench b;
        b.grant();

        const Json body =
            Json()
                .set("reason", "why")
                .set("command", Json().set("action", "check-now").set("machines", Json(Json::Array{ b.machine })));
        for (const std::string& who : { b.admin, b.eve, std::string("shared"), b.key })
        {
            const auto a = b.s->call("POST", "/admin/automation/run", who, body);
            REQUIRE_MESSAGE((a.status == 403 || a.status == 401), a.text);
        }

        const std::string other = b.accessKey("read private change approve", "no-run");
        REQUIRE(!b.tool("run_script", b.args(), other).failure.empty());
        UPDRAFT_COMPARE(b.queued(), std::size_t(0));
        // Only an admin hands it on, and it ends with their role.
        b.s->add("oli", Role::Operator);
        const auto a =
            b.s->call("POST", "/admin/access-keys", b.s->token("oli"),
                      json(R"({"password":"made up for tests","name":"x","scopes":["read","run"],"days":3})"));
        UPDRAFT_COMPARE(a.status, 400);
        const auto lowerRole = [&]
        {
            auto& store = b.s->server().accounts().store();
            auto eve = *store.byName("eve");
            eve.role = Role::Operator;
            REQUIRE(store.save(eve));
        };

        b.s->server().exclusively(lowerRole);
        REQUIRE(!b.tool("run_script", b.args()).failure.empty());
        UPDRAFT_COMPARE(b.queued(), std::size_t(0));
    }

    void whatIsNotGrantedIsNotApproved()
    {
        Bench b;
        b.grant({ "command:run-script", "command:restart" });
        refuses(b, "run_script", b.args("dir\n", kStranger), "not granted for the machine");
        refuses(b, "run_action",
                Json().set("what", "check-now").set("reason", "why").set("machines", Json(Json::Array{ b.machine })),
                "may not approve that (check-now)");
        refuses(b, "run_script", b.args().set("reason", " "), "say why");
        refuses(b, "run_script", b.args().set("valid_minutes", 5000), "240");
        REQUIRE(!b.tool("run_script", json(R"({"interpreter":"cmd","body":"dir","reason":"why","all":true})"))
                     .failure.empty());
        // An action that needs two people.
        b.fleet.file = *TrustFile::parse(*Fs::readFile(b.updates + "/trust.json", 1 << 20), nullptr);
        b.fleet.file.twoPersonActions = { "restart" };
        b.publishFleet();
        refuses(b, "run_action",
                Json().set("what", "restart").set("reason", "why").set("machines", Json(Json::Array{ b.machine })),
                "Two people");
        b.runs(b.args());
    }

    // The same key granted as a person's could do everything a person may. It does nothing.
    void aKeyThatIsNoAutomationApprovesNothing()
    {
        Bench b;
        b.grant({ "command:run-script" }, Account::Kind::Person);
        refuses(b, "run_script", b.args(), "no automation");
        REQUIRE(Text::contains(b.automation()["problem"].asString(), "no automation"));
    }

    void aScriptNeedsAVouch()
    {
        Bench b(true, false);
        b.grant();
        refuses(b, "run_script", b.args(), "Nobody has vouched");
        refuses(b, "run_action",
                Json().set("what", "check-now").set("reason", "why").set("machines", Json(Json::Array{ b.machine })),
                "Nobody has vouched");
        b.vouch();
        b.runs(b.args());
    }

    // A machine that took another name: an AI picks machines by what they call themselves, so nothing is sent there
    // until a person looked at it.
    void aMachineHasTheNameSomebodyVouchedFor()
    {
        Bench b;
        b.grant();
        UPDRAFT_COMPARE(MachineName::reported(b.listed()), std::string("OLDPC"));
        const std::string before = b.runs(b.args());
        const auto action = [&](const char* what)
        {
            return Json().set("what", what).set("reason", "why").set("machines", Json(Json::Array{ b.machine }));
        };

        const auto setHostname = [&]
        {
            REQUIRE(b.s->server().accounts().store().db().execute(
                "UPDATE machine_names SET hostname = 'DC01' WHERE machine = ?", { b.machine }));
        };

        b.s->server().exclusively(setHostname); // as if it had reported that
        UPDRAFT_COMPARE(MachineName::reported(b.listed()), std::string("DC01"));
        refuses(b, "run_script", b.args(), "vouched for the name");
        refuses(b, "run_script", b.args(), "Draft it"); // the other way: a person signs it

        for (const char* what : { "check-now", "restart" })
        {
            refuses(b, "run_action", action(what), "vouched for the name");
        }

        const auto stopped =
            b.tool("control_automatic_command", Json().set("command", before).set("op", "stop").set("reason", "why"));
        REQUIRE_MESSAGE(stopped.failure.empty(), stopped.failure);
        b.vouch();
        REQUIRE(b.tool("run_action", action("check-now")).failure.empty());
        UPDRAFT_COMPARE(
            b.s->call("POST", "/admin/machines/" + b.machine + "/access", b.admin, Json().set("access", "shut")).status,
            200);
        refuses(b, "run_script", b.args(), "shut out");
        refuses(b, "run_action", action("check-now"), "shut out");
    }

    void theOwnerOfTheMachineDecides()
    {
        Bench b(false);
        b.grant();
        const std::string id = b.runs(b.args());
        REQUIRE_MESSAGE(b.pc.run() == Cli::Ok, b.pc.error);
        UPDRAFT_COMPARE(b.ran, 0);
        UPDRAFT_COMPARE(b.result(id), std::string("refused automation-off"));
    }

    void stopMeansStop()
    {
        Bench b;
        b.grant();
        b.runs(b.args());
        b.s->add("oli", Role::Operator);
        const std::string oli = b.s->token("oli");
        UPDRAFT_COMPARE(b.s->call("POST", "/admin/automation/stop", oli).status, 200);
        REQUIRE(Text::contains(b.automation()["stopped"]["by"].asString(), "oli"));
        refuses(b, "run_script", b.args(), "stopped automation");
        REQUIRE_MESSAGE(b.pc.run() == Cli::Ok, b.pc.error);
        UPDRAFT_COMPARE(b.ran, 0); // signed before, and taken back

        b.again(); // a restart forgets nothing
        refuses(b, "run_script", b.args(), "stopped automation");
        UPDRAFT_COMPARE(b.s->call("POST", "/admin/automation/resume", oli).status, 403);
        REQUIRE(!b.tool("resume_automation", Json(Json::Object{})).failure.empty()); // there is no such tool
        UPDRAFT_COMPARE(b.s->call("POST", "/admin/automation/resume", b.admin).status, 200);
        REQUIRE_MESSAGE(b.pc.run() == Cli::Ok, b.pc.error);
        UPDRAFT_COMPARE(b.ran, 0);
        b.runs(b.args());
        REQUIRE_MESSAGE(b.pc.run() == Cli::Ok, b.pc.error);
        UPDRAFT_COMPARE(b.ran, 1);
        REQUIRE((b.recorded("automation-stopped", "oli") && b.recorded("automation-resumed", "ada")));
        // An AI client may stop it, too.
        REQUIRE(b.tool("stop_automation", Json(Json::Object{})).failure.empty());
        REQUIRE(b.automation().contains("stopped"));
    }

    void updraftctlStopsIt()
    {
        Bench b;
        b.grant();
        std::string said;
        const auto run = [&](std::vector<std::string> args, const std::string& who)
        {
            args.insert(args.begin(), { "fleet", "automation" });
            args.insert(args.end(), { "--server", b.s->base(), "--token-file", ::updraft::test::tokenFile(who) });
            const auto r = base::Process::run(UPDRAFTCTL_EXE, args);
            said = r.output + r.errorOutput;
            return r.exitCode;
        };

        const auto has = [&](const std::string& text)
        {
            return Text::contains(said, text);
        };

        REQUIRE_MESSAGE((run({}, b.admin) == 0 && has("bot: on, 0 of 60") && has("may command:run-script") &&
                         has("on " + b.machine)),
                        said);
        REQUIRE_MESSAGE((run({ "stop" }, b.admin) == 0 && has("stopped by ada")), said);
        refuses(b, "run_script", b.args(), "stopped automation");
        b.s->add("oli", Role::Operator);
        UPDRAFT_COMPARE(run({ "resume" }, b.s->token("oli")), 1);
        REQUIRE_MESSAGE((run({ "resume" }, b.admin) == 0 && has("bot: on")), said);
        UPDRAFT_COMPARE(run({ "begin" }, b.admin), 2);
    }

    // Without the option nothing new is signed, but what waits can still be taken back; and what the database can't say
    // is no yes.
    void stopNeedsNoKeyAndDoubtApprovesNothing()
    {
        Bench b;
        b.grant();
        b.runs(b.args());
        b.automateAs.clear();
        b.again();
        refuses(b, "run_script", b.args(), "approves no commands by itself");
        UPDRAFT_COMPARE(b.s->call("POST", "/admin/automation/stop", b.admin).status, 200);
        REQUIRE_MESSAGE(b.pc.run() == Cli::Ok, b.pc.error);
        UPDRAFT_COMPARE(b.ran, 0);

        b.automateAs = "bot";
        b.again();
        refuses(b, "run_script", b.args(), "stopped automation");
        const auto dropStopTable = [&]
        {
            REQUIRE(b.s->server().accounts().store().db().execute("DROP TABLE automation_stopped"));
        };

        b.s->server().exclusively(dropStopTable);
        refuses(b, "run_script", b.args(), "can't tell whether");
    }

    void severalInOneSecondAllArrive()
    {
        Bench b;
        b.grant();

        for (int i = 0; i < 4; ++i)
        {
            b.runs(b.args());
        }

        REQUIRE_MESSAGE(b.pc.run() == Cli::Ok, b.pc.error);
        REQUIRE_MESSAGE(b.pc.run() == Cli::Ok, b.pc.error);
        UPDRAFT_COMPARE(b.ran, 4);
    }

    void anHourHasItsLimit()
    {
        Bench b;
        b.grant();
        const Json check =
            Json().set("what", "check-now").set("reason", "why").set("machines", Json(Json::Array{ b.machine }));

        for (int i = 0; i < AutomationApprover::kPerHour; ++i)
        {
            REQUIRE(b.tool("run_action", check).failure.empty());
        }

        refuses(b, "run_action", check, "in the last hour");
        b.again();
        refuses(b, "run_action", check, "in the last hour");
    }

    void onlyItsOwnWorkIsControlled()
    {
        Bench b;
        b.grant();
        const auto stop = [](const std::string& id)
        {
            return Json().set("command", id).set("op", "stop").set("reason", "why");
        };

        refuses(b, "control_automatic_command", stop(b.send(b.script("ver\n"))),
                "only the commands it approved itself");
        const auto r = b.tool("control_automatic_command", stop(b.runs(b.args())));
        REQUIRE_MESSAGE(r.failure.empty(), r.failure);
    }

    void itsKeyIsApart()
    {
        test::TempDir dir;
        const std::string up = dir.path() + "/updates";
        const std::string signer = dir.path() + "/signer";
        const auto problem = [&](const AutomationApprover::Options& o)
        {
            return AutomationApprover::problem(o, { "berlin", signer }, up, "root.pem");
        };

        UPDRAFT_COMPARE(problem({ "bot", dir.path() + "/bot" }), std::string());

        for (const auto& o : std::vector<AutomationApprover::Options>
        {
            { "bot", signer },
            { "bot", signer + "/bot" },
            { "bot", up },
            { "bot", dir.path() },
            { "berlin", dir.path() + "/bot" },
            { "bot", "" },
            { "", dir.path() + "/bot" },
            { "b t", dir.path() + "/bot" }
        })
        {
            REQUIRE_MESSAGE(!problem(o).empty(), (o.account + " " + o.keys));
        }

        REQUIRE(!AutomationApprover::problem({ "bot", dir.path() + "/bot" }, {}, up, "").empty());

        // A stolen key: another account in its place, and the old one is revoked by whoever grants it.
        Bench b;
        b.grant();
        UPDRAFT_COMPARE(b.s->call("POST", "/admin/automation/replace", b.admin, Json().set("replace", "bot")).status,
                        400);
        UPDRAFT_COMPARE(b.s->call("POST", "/admin/automation/replace", b.admin, Json().set("replace", "bot-2")).status,
                        200);
        const auto replaceKey = [&](const certs::RenewalRound& r, certs::TrustEditor& e)
        {
            REQUIRE(r.requests.size() == 1);
            UPDRAFT_COMPARE(e.replace("bot", r.requests[0].request(), b.days(30)), std::string());
        };

        const auto a = b.atTheRoot(replaceKey);
        REQUIRE_MESSAGE(a.status == 200, a.text);
        b.runs(b.args());
        UPDRAFT_COMPARE(b.automation()["account"].asString(), std::string("bot-2"));
    }
};

UPDRAFT_CASE(TstAutomationApprover, aScriptRunsAndItsOutputIsRead)
UPDRAFT_CASE(TstAutomationApprover, manyCommandsLaterAndAFullQueue)
UPDRAFT_CASE(TstAutomationApprover, onlyAKeyMadeForItRunsSomething)
UPDRAFT_CASE(TstAutomationApprover, whatIsNotGrantedIsNotApproved)
UPDRAFT_CASE(TstAutomationApprover, aKeyThatIsNoAutomationApprovesNothing)
UPDRAFT_CASE(TstAutomationApprover, aScriptNeedsAVouch)
UPDRAFT_CASE(TstAutomationApprover, aMachineHasTheNameSomebodyVouchedFor)
UPDRAFT_CASE(TstAutomationApprover, theOwnerOfTheMachineDecides)
UPDRAFT_CASE(TstAutomationApprover, stopMeansStop)
UPDRAFT_CASE(TstAutomationApprover, updraftctlStopsIt)
UPDRAFT_CASE(TstAutomationApprover, stopNeedsNoKeyAndDoubtApprovesNothing)
UPDRAFT_CASE(TstAutomationApprover, severalInOneSecondAllArrive)
UPDRAFT_CASE(TstAutomationApprover, anHourHasItsLimit)
UPDRAFT_CASE(TstAutomationApprover, onlyItsOwnWorkIsControlled)
UPDRAFT_CASE(TstAutomationApprover, itsKeyIsApart)
