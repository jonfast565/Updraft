// Commands that no person signs: who may ask for one, what the server signs, what a real machine makes of it, and that
// Stop means stop.
#include "../../libs/fleet_server/src/AutomationApprover.h"
#include "AutomationBench.h"
#include "support/CtlSession.h"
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
    using Bench = test::AutomationBench;

    static Json json(const std::string& text) { return Bench::json(text); }

    static void refuses(Bench& b, const std::string& tool, const Json& args, const std::string& because)
    {
        const std::size_t before = b.queued();
        const auto otherTool = b.tool(tool, args);

        REQUIRE_MESSAGE(Text::contains(otherTool.failure, because),
                        ("'" + otherTool.failure + "' instead of " + because));
        UPDRAFT_COMPARE(b.queued(), before);
    }

public:
    void aScriptRunsAndItsOutputIsRead()
    {
        Bench bench;

        refuses(bench, "run_script", bench.args(), "it has no certificate");
        bench.grant();
        UPDRAFT_COMPARE(bench.automation()["problem"].asString(), std::string());

        const std::string id = bench.runs(bench.args());

        REQUIRE_MESSAGE(bench.pc.run() == Cli::Ok, bench.pc.error);
        UPDRAFT_COMPARE(bench.ran, 1);
        UPDRAFT_COMPARE(bench.result(id), std::string("applied"));

        const Json where = Json().set("command", id).set("machine", bench.machine);
        const auto all = bench.tool("get_automatic_output", where);

        REQUIRE_MESSAGE(all.failure.empty(), all.failure);
        UPDRAFT_COMPARE(test::OrdersBench::text(all.value), std::string(Bench::kSaid));
        UPDRAFT_COMPARE(all.value["sealed"].asString(), std::string("opened"));

        // Asked again for what comes after the end: nothing is missing, and that doesn't depend on who asked before.
        const auto after = bench.tool("get_automatic_output", Json(where).set("after", all.value["next"]));

        UPDRAFT_COMPARE(after.value["chunks"].size(), std::size_t(0));
        UPDRAFT_COMPARE(after.value["sealed"].asString(), std::string("opened"));

        // So does whoever reads it with updraftctl: with the output alone, and among all results.
        for (const std::vector<std::string>& ask :
             {
                 std::vector<std::string>{ "fleet", "output", "--command", id, "--machine", bench.machine },
                 { "fleet", "results", id }
             })
        {
            test::CtlSession::use(bench.admin);

            std::vector<std::string> args = ask;

            args.insert(args.end(), { "--server", bench.s->base(), "--root", bench.rootFile });

            const auto result = base::Process::run(UPDRAFTCTL_EXE, args);

            REQUIRE_MESSAGE(Text::contains(result.output, "all quiet"), (result.output + result.errorOutput));
        }

        // Everybody sees that no person signed it, and those who may read scripts see who asked, why, and what ran.
        const Json listed = bench.s->call("GET", "/admin/commands", bench.admin).body["commands"][0];

        UPDRAFT_COMPARE(listed["automatic"]["reason"].asString(), std::string("to see what is there"));
        REQUIRE(Text::contains(listed["automatic"]["by"].asString(), "eve"));
        bench.s->add("vic", Role::Viewer);

        const Json seen = bench.s->call("GET", "/admin/commands", bench.s->token("vic")).body["commands"][0];

        REQUIRE((seen["automatic"].isObject() && seen["automatic"].size() == 0));

        const auto told = [&](const std::string& scopes)
        {
            return bench.tool("list_commands", Json(Json::Object{}), bench.accessKey(scopes, scopes))
                .value["commands"][0]["automatic"];
        };

        const Json little = told("read"); // a key made for reading is told no more than a viewer

        REQUIRE((little.isObject() && little.size() == 0));
        UPDRAFT_COMPARE(told("read private")["reason"].asString(), std::string("to see what is there"));
        REQUIRE(bench.recorded("automation-ran", "to see what is there"));

        const Json sent = bench.s->call("GET", "/admin/commands/" + id + "/script", bench.admin).body;
        fleet::Command command;
        command.id = id;
        command.account = "bot";
        command.sealedScript = base::Crypto::fromBase64Up(sent["sealed"].asString(), 1 << 20).value_or("");
        std::string why;
        const auto read = sealed_script::ScriptSealer::open(command, bench.kim, &why);

        REQUIRE_MESSAGE(read, why);
        UPDRAFT_COMPARE(read->body, std::string("dir\n"));

        // The output of a person's command is not opened here.
        const std::string kims = bench.send(bench.script("ver\n"));

        REQUIRE(!bench.tool("get_automatic_output", Json().set("command", kims).set("machine", bench.machine))
                     .failure.empty());
    }

    // Many newer commands: its output is found all the same. And neither people nor automation take the room of the
    // other.
    void manyCommandsLaterAndAFullQueue()
    {
        Bench bench;

        bench.grant();

        const std::string id = bench.runs(bench.args());

        REQUIRE_MESSAGE(bench.pc.run() == Cli::Ok, bench.pc.error);

        const auto fill = [&](const std::string& name, int count, bool automatic)
        {
            const auto addCommands = [&]
            {
                auto& db = bench.s->server().accounts().store().db();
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

            bench.s->server().exclusively(addCommands);
        };

        fill("auto", CommandQueue::kMaxStored - 1, true);

        for (const std::vector<std::string>& ask :
             {
                 std::vector<std::string>{ "fleet", "output", "--command", id, "--machine", bench.machine },
                 { "fleet", "results", id }
             })
        {
            test::CtlSession::use(bench.admin);

            std::vector<std::string> args = ask;

            args.insert(args.end(), { "--server", bench.s->base(), "--root", bench.rootFile });

            const auto result = base::Process::run(UPDRAFTCTL_EXE, args);

            REQUIRE_MESSAGE(Text::contains(result.output, "all quiet"), (result.output + result.errorOutput));
        }

        refuses(bench, "run_script", bench.args(), "keeps as many commands of automation");
        REQUIRE(!bench.send(bench.script("ver\n")).empty());

        const auto dropCommands = [&]
        {
            REQUIRE(bench.s->server().accounts().store().db().execute("DELETE FROM commands WHERE account = 'auto'"));
        };

        bench.s->server().exclusively(dropCommands);
        fill("people", CommandQueue::kMaxStored - 1, false);
        bench.runs(bench.args());
    }

    // Neither a session nor a key without the tick.
    void onlyAKeyMadeForItRunsSomething()
    {
        Bench bench;

        bench.grant();

        const Json body =
            Json()
                .set("reason", "why")
                .set("command", Json().set("action", "check-now").set("machines", Json(Json::Array{ bench.machine })));
        const std::string other = bench.accessKey("read private change approve", "no-run");

        for (const std::string& who : { bench.admin, bench.eve, other })
        {
            const auto answer = bench.s->call("POST", "/admin/automation/run", who, body);

            REQUIRE_MESSAGE((answer.status == 403 || answer.status == 401), answer.text);
        }

        REQUIRE(!bench.tool("run_script", bench.args(), other).failure.empty());
        UPDRAFT_COMPARE(bench.queued(), std::size_t(0));

        // Only an admin hands it on, and it ends with their role.
        bench.s->add("oli", Role::Operator);

        const auto answer =
            bench.s->call("POST", "/admin/access-keys", bench.s->token("oli"),
                          json(R"({"password":"made up for tests","name":"x","scopes":["read","run"],"days":3})"));

        UPDRAFT_COMPARE(answer.status, 400);

        const auto lowerRole = [&]
        {
            auto& store = bench.s->server().accounts().store();
            auto eve = *store.byName("eve");
            eve.role = Role::Operator;

            REQUIRE(store.save(eve));
        };

        bench.s->server().exclusively(lowerRole);
        REQUIRE(!bench.tool("run_script", bench.args()).failure.empty());
        UPDRAFT_COMPARE(bench.queued(), std::size_t(0));
    }

    void whatIsNotGrantedIsNotApproved()
    {
        Bench bench;

        bench.grant({ "command:run-script", "command:restart" });
        refuses(bench, "run_script", bench.args("dir\n", kStranger), "not granted for the machine");
        refuses(
            bench, "run_action",
            Json().set("what", "check-now").set("reason", "why").set("machines", Json(Json::Array{ bench.machine })),
            "may not approve that (check-now)");
        refuses(bench, "run_script", bench.args().set("reason", " "), "say why");
        refuses(bench, "run_script", bench.args().set("valid_minutes", 5000), "240");
        REQUIRE(!bench.tool("run_script", json(R"({"interpreter":"cmd","body":"dir","reason":"why","all":true})"))
                     .failure.empty());

        // An action that needs two people.
        bench.fleet.file = *TrustFile::parse(*Fs::readFile(bench.updates + "/trust.json", 1 << 20), nullptr);
        bench.fleet.file.twoPersonActions = { "restart" };
        bench.publishFleet();
        refuses(bench, "run_action",
                Json().set("what", "restart").set("reason", "why").set("machines", Json(Json::Array{ bench.machine })),
                "Two people");
        bench.runs(bench.args());
    }

    // The same key granted as a person's could do everything a person may. It does nothing.
    void aKeyThatIsNoAutomationApprovesNothing()
    {
        Bench bench;

        bench.grant({ "command:run-script" }, Account::Kind::Person);
        refuses(bench, "run_script", bench.args(), "no automation");
        REQUIRE(Text::contains(bench.automation()["problem"].asString(), "no automation"));
    }

    void aScriptNeedsAVouch()
    {
        Bench bench(true, false);

        bench.grant();
        refuses(bench, "run_script", bench.args(), "Nobody has vouched");
        refuses(
            bench, "run_action",
            Json().set("what", "check-now").set("reason", "why").set("machines", Json(Json::Array{ bench.machine })),
            "Nobody has vouched");
        bench.vouch();
        bench.runs(bench.args());
    }

    // A machine that took another name: an AI picks machines by what they call themselves, so nothing is sent there
    // until a person looked at it.
    void aMachineHasTheNameSomebodyVouchedFor()
    {
        Bench bench;

        bench.grant();
        UPDRAFT_COMPARE(MachineName::reported(bench.listed()), std::string("OLDPC"));

        const std::string before = bench.runs(bench.args());

        const auto action = [&](const char* what)
        {
            return Json().set("what", what).set("reason", "why").set("machines", Json(Json::Array{ bench.machine }));
        };

        const auto setHostname = [&]
        {
            REQUIRE(bench.s->server().accounts().store().db().execute(
                "UPDATE machine_names SET hostname = 'DC01' WHERE machine = ?", { bench.machine }));
        };

        bench.s->server().exclusively(setHostname); // as if it had reported that
        UPDRAFT_COMPARE(MachineName::reported(bench.listed()), std::string("DC01"));
        refuses(bench, "run_script", bench.args(), "vouched for the name");
        refuses(bench, "run_script", bench.args(), "Draft it"); // the other way: a person signs it

        for (const char* what : { "check-now", "restart" })
        {
            refuses(bench, "run_action", action(what), "vouched for the name");
        }

        const auto stopped = bench.tool("control_automatic_command",
                                        Json().set("command", before).set("op", "stop").set("reason", "why"));

        REQUIRE_MESSAGE(stopped.failure.empty(), stopped.failure);
        bench.vouch();
        REQUIRE(bench.tool("run_action", action("check-now")).failure.empty());
        UPDRAFT_COMPARE(bench.s
                            ->call("POST", "/admin/machines/" + bench.machine + "/access", bench.admin,
                                   Json().set("access", "shut"))
                            .status,
                        200);
        refuses(bench, "run_script", bench.args(), "shut out");
        refuses(bench, "run_action", action("check-now"), "shut out");
    }

    void theOwnerOfTheMachineDecides()
    {
        Bench bench(false);

        bench.grant();

        const std::string id = bench.runs(bench.args());

        REQUIRE_MESSAGE(bench.pc.run() == Cli::Ok, bench.pc.error);
        UPDRAFT_COMPARE(bench.ran, 0);
        UPDRAFT_COMPARE(bench.result(id), std::string("refused automation-off"));
    }

    void stopMeansStop()
    {
        Bench bench;

        bench.grant();
        bench.runs(bench.args());
        bench.s->add("oli", Role::Operator);

        const std::string oli = bench.s->token("oli");

        UPDRAFT_COMPARE(bench.s->call("POST", "/admin/automation/stop", oli).status, 200);
        REQUIRE(Text::contains(bench.automation()["stopped"]["by"].asString(), "oli"));
        refuses(bench, "run_script", bench.args(), "stopped automation");
        REQUIRE_MESSAGE(bench.pc.run() == Cli::Ok, bench.pc.error);
        UPDRAFT_COMPARE(bench.ran, 0); // signed before, and taken back

        bench.again(); // a restart forgets nothing
        refuses(bench, "run_script", bench.args(), "stopped automation");
        UPDRAFT_COMPARE(bench.s->call("POST", "/admin/automation/resume", oli).status, 403);
        REQUIRE(!bench.tool("resume_automation", Json(Json::Object{})).failure.empty()); // there is no such tool
        UPDRAFT_COMPARE(bench.s->call("POST", "/admin/automation/resume", bench.admin).status, 200);
        REQUIRE_MESSAGE(bench.pc.run() == Cli::Ok, bench.pc.error);
        UPDRAFT_COMPARE(bench.ran, 0);
        bench.runs(bench.args());
        REQUIRE_MESSAGE(bench.pc.run() == Cli::Ok, bench.pc.error);
        UPDRAFT_COMPARE(bench.ran, 1);
        REQUIRE((bench.recorded("automation-stopped", "oli") && bench.recorded("automation-resumed", "ada")));

        // An AI client may stop it, too.
        REQUIRE(bench.tool("stop_automation", Json(Json::Object{})).failure.empty());
        REQUIRE(bench.automation().contains("stopped"));
    }

    void updraftctlStopsIt()
    {
        Bench bench;

        bench.grant();

        std::string said;

        const auto run = [&](std::vector<std::string> args, const std::string& who)
        {
            test::CtlSession::use(who);
            args.insert(args.begin(), { "fleet", "automation" });
            args.insert(args.end(), { "--server", bench.s->base() });

            const auto result = base::Process::run(UPDRAFTCTL_EXE, args);

            said = result.output + result.errorOutput;
            return result.exitCode;
        };

        const auto has = [&](const std::string& text)
        {
            return Text::contains(said, text);
        };

        REQUIRE_MESSAGE((run({}, bench.admin) == 0 && has("bot: on, 0 of 60") && has("may command:run-script") &&
                         has("on " + bench.machine)),
                        said);
        REQUIRE_MESSAGE((run({ "stop" }, bench.admin) == 0 && has("stopped by ada")), said);
        refuses(bench, "run_script", bench.args(), "stopped automation");
        bench.s->add("oli", Role::Operator);
        UPDRAFT_COMPARE(run({ "resume" }, bench.s->token("oli")), 1);
        REQUIRE_MESSAGE((run({ "resume" }, bench.admin) == 0 && has("bot: on")), said);
        UPDRAFT_COMPARE(run({ "begin" }, bench.admin), 2);
    }

    // Without the option nothing new is signed, but what waits can still be taken back; and what the database can't say
    // is no yes.
    void stopNeedsNoKeyAndDoubtApprovesNothing()
    {
        Bench bench;

        bench.grant();
        bench.runs(bench.args());
        bench.automateAs.clear();
        bench.again();
        refuses(bench, "run_script", bench.args(), "approves no commands by itself");
        UPDRAFT_COMPARE(bench.s->call("POST", "/admin/automation/stop", bench.admin).status, 200);
        REQUIRE_MESSAGE(bench.pc.run() == Cli::Ok, bench.pc.error);
        UPDRAFT_COMPARE(bench.ran, 0);

        bench.automateAs = "bot";
        bench.again();
        refuses(bench, "run_script", bench.args(), "stopped automation");

        const auto dropStopTable = [&]
        {
            REQUIRE(bench.s->server().accounts().store().db().execute("DROP TABLE automation_stopped"));
        };

        bench.s->server().exclusively(dropStopTable);
        refuses(bench, "run_script", bench.args(), "can't tell whether");
    }

    void severalInOneSecondAllArrive()
    {
        Bench bench;

        bench.grant();

        for (int i = 0; i < 4; ++i)
        {
            bench.runs(bench.args());
        }

        REQUIRE_MESSAGE(bench.pc.run() == Cli::Ok, bench.pc.error);
        REQUIRE_MESSAGE(bench.pc.run() == Cli::Ok, bench.pc.error);
        UPDRAFT_COMPARE(bench.ran, 4);
    }

    void anHourHasItsLimit()
    {
        Bench bench;

        bench.grant();

        const Json check =
            Json().set("what", "check-now").set("reason", "why").set("machines", Json(Json::Array{ bench.machine }));

        for (int i = 0; i < AutomationApprover::kPerHour; ++i)
        {
            REQUIRE(bench.tool("run_action", check).failure.empty());
        }

        refuses(bench, "run_action", check, "in the last hour");
        bench.again();
        refuses(bench, "run_action", check, "in the last hour");
    }

    void onlyItsOwnWorkIsControlled()
    {
        Bench bench;

        bench.grant();

        const auto stop = [](const std::string& id)
        {
            return Json().set("command", id).set("op", "stop").set("reason", "why");
        };

        refuses(bench, "control_automatic_command", stop(bench.send(bench.script("ver\n"))),
                "only the commands it approved itself");

        const auto tool = bench.tool("control_automatic_command", stop(bench.runs(bench.args())));

        REQUIRE_MESSAGE(tool.failure.empty(), tool.failure);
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
        Bench bench;

        bench.grant();
        UPDRAFT_COMPARE(
            bench.s->call("POST", "/admin/automation/replace", bench.admin, Json().set("replace", "bot")).status, 400);
        UPDRAFT_COMPARE(
            bench.s->call("POST", "/admin/automation/replace", bench.admin, Json().set("replace", "bot-2")).status,
            200);

        const auto replaceKey = [&](const certs::RenewalRound& r, certs::TrustEditor& e)
        {
            REQUIRE(r.requests.size() == 1);
            UPDRAFT_COMPARE(e.replace("bot", r.requests[0].request(), bench.days(30)), std::string());
        };

        const auto one = bench.atTheRoot(replaceKey);

        REQUIRE_MESSAGE(one.status == 200, one.text);
        bench.runs(bench.args());
        UPDRAFT_COMPARE(bench.automation()["account"].asString(), std::string("bot-2"));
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
