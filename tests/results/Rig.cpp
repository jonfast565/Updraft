#include "Rig.h"

#include "support/TestAdmin.h"

#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "Output.h"
#include "support/Answered.h"
#include "support/Fetch.h"
#include "support/Process.h"
#include "support/SealedScripts.h"
#include "support/TestMachines.h"
#include "support/TestUtil.h"
#include "support/Vouching.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandTarget.h"

#include <memory>

using namespace updraft;

void Rig::start()
{
    FleetServer::Options options;
    options.http.port = port;
    options.dataFile = dir.path() + "/fleet.sqlite";

    server = std::make_unique<FleetServer>(options);

    std::string why;

    REQUIRE_MESSAGE(server->start(&why), why);
    updraft::test::TestMachines::of(*server);
    updraft::test::TestAdmin::of(*server);
    env.insert("UPDRAFT_FLEET_SESSION", test::TestAdmin::kToken);
    port = server->port();
}

void Rig::report(const base::Json& entry) const
{
    base::Json list = base::Json::Array{};

    list.push(entry);

    const auto result =
        test::Fetch::run("POST", url() + "/v1/report", "", base::Json().set("reports", std::move(list)).dump());

    REQUIRE_MESSAGE(result.status == 200, result.body);
    REQUIRE_MESSAGE((*base::Json::parse(result.body))["accepted"].asInt() == 1, result.body);
}

void Rig::machines(int n)
{
    known = n;

    for (int i = 0; i < n; ++i)
    {
        report(*base::Json::parse(R"({"type":"telemetry","machine":")" + id(i) +
                                  R"(","platform":"linux-x64","agent":"1.0","label":"web)" + std::to_string(i) +
                                  R"(","facts":{}})"));
    }

    for (int i = 0; i < n; ++i)
    {
        test::Vouching::by(fleet, pat, *server, id(i));
    }
}

std::string Rig::send(fleet::CommandAction action, const std::string& product, const std::string& version)
{
    fleet::Command command;
    command.serial = ++serial;
    command.id = "cmd-" + std::to_string(serial);
    command.issued = base::Time::now() - std::chrono::minutes(1);
    command.expires = base::Time::now() + std::chrono::hours(1);
    command.action = action;
    command.product = product;
    command.version = version;
    command.allMachines = action != fleet::CommandAction::RunScript;

    for (int i = 0; i < known && !command.allMachines; ++i)
    {
        command.machines.push_back(id(i));
    }

    command.script.interpreter = "sh";
    command.script.body = "echo hi\n";
    command.packages.op = fleet::Packages::Op::Install;

    command.packages.packages =
    {
        {
            "htop",
            ""
        }
    };

    const auto result = test::Fetch::run("POST", url() + "/admin/commands", ::updraft::test::TestAdmin::kToken,
                                         test::SealedScripts::sign(command, pat));

    REQUIRE_MESSAGE(result.status == 200, result.body);

    if (!command.allMachines)
    {
        scripts.insert(command.id);
    }

    return command.id;
}

void Rig::finish(const std::string& command, int n, int exitCode, const std::string& text) const
{
    const base::Json head = base::Json().set("machine", id(n)).set("command", command);
    base::Json json = head;

    if (scripts.contains(command))
    {
        test::SealedScripts::Ran ran
        {
            command,
            id(n),
            test::TestMachines::secretOf(*server, id(n)),
            { pat.pair.publicKey }
        };

        report(ran.says("out", text));
        report(ran.ends(exitCode == 0 ? "applied" : "failed"));
    }
    else
    {
        report(json.set("type", "command_output").set("seq", 1).set("stream", "out").set("data", text));
    }

    json = head;
    report(json.set("type", "command_result")
               .set("outcome", exitCode == 0 ? "applied" : "failed")
               .set("code", exitCode == 0 ? "" : "exit")
               .set("final", true)
               .set("exit_code", exitCode)
               .set("timed_out", false)
               .set("bytes", std::int64_t(text.size()))
               .set("truncated", false)
               .set("checks", base::Json(base::Json::Array{})));
}

void Rig::answer(const std::string& command, int n, const std::string& outcome, const std::string& code,
                 bool final) const
{
    report(base::Json()
               .set("type", "command_result")
               .set("machine", id(n))
               .set("command", command)
               .set("outcome", outcome)
               .set("code", code)
               .set("final", final));
}

std::vector<std::string> Rig::args(std::vector<std::string> a) const
{
    if (a[0] == "results")
    {
        a.insert(a.begin() + 1, { "--key", key() });
    }

    a.insert(a.begin(), "fleet");
    a.insert(a.end(), { "--server", url() });
    return a;
}

Output Rig::ctl(std::vector<std::string> a) const
{
    test::Process process;

    process.setProcessEnvironment(env);

    const test::Answered::Call call = test::Answered::yes(UPDRAFTCTL_EXE, args(std::move(a)));

    process.start(call.program, call.args);
    REQUIRE(process.waitForFinished(60000));

    return
    {
        process.exitCode(), base::Text::replaceAll(std::string(process.readAllStandardOutput()), "\r\n", "\n"),
        std::string(process.readAllStandardError())
    };
}
