#include "Rig.h"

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
    FleetServer::Options o;
    o.http.port = port;
    o.adminToken = "admin";
    o.dataFile = dir.path() + "/fleet.sqlite";
    server = std::make_unique<FleetServer>(o);
    std::string why;
    REQUIRE_MESSAGE(server->start(&why), why);
    updraft::test::TestMachines::of(*server);
    port = server->port();
}

void Rig::report(const base::Json& entry) const
{
    base::Json list = base::Json::Array{};
    list.push(entry);
    const auto a =
        test::Fetch::run("POST", url() + "/v1/report", "", base::Json().set("reports", std::move(list)).dump());
    REQUIRE_MESSAGE(a.status == 200, a.body);
    REQUIRE_MESSAGE((*base::Json::parse(a.body))["accepted"].asInt() == 1, a.body);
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
    fleet::Command c;
    c.serial = ++serial;
    c.id = "cmd-" + std::to_string(serial);
    c.issued = base::Time::now() - std::chrono::minutes(1);
    c.expires = base::Time::now() + std::chrono::hours(1);
    c.action = action;
    c.product = product;
    c.version = version;
    c.allMachines = action != fleet::CommandAction::RunScript;

    for (int i = 0; i < known && !c.allMachines; ++i)
    {
        c.machines.push_back(id(i));
    }

    c.script.interpreter = "sh";
    c.script.body = "echo hi\n";
    c.packages.op = fleet::Packages::Op::Install;

    c.packages.packages =
    {
        {
            "htop",
            ""
        }
    };

    const auto a = test::Fetch::run("POST", url() + "/admin/commands", "admin", test::SealedScripts::sign(c, pat));
    REQUIRE_MESSAGE(a.status == 200, a.body);

    if (!c.allMachines)
    {
        scripts.insert(c.id);
    }

    return c.id;
}

void Rig::finish(const std::string& command, int n, int exitCode, const std::string& text) const
{
    const base::Json head = base::Json().set("machine", id(n)).set("command", command);
    base::Json r = head;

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
        report(r.set("type", "command_output").set("seq", 1).set("stream", "out").set("data", text));
    }

    r = head;
    report(r.set("type", "command_result")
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
    a.insert(a.end(), { "--server", url(), "--token-file", ::updraft::test::tokenFile("admin") });
    return a;
}

Output Rig::ctl(std::vector<std::string> a) const
{
    test::Process p;
    p.setProcessEnvironment(env);
    const test::Answered::Call c = test::Answered::yes(UPDRAFTCTL_EXE, args(std::move(a)));
    p.start(c.program, c.args);
    REQUIRE(p.waitForFinished(60000));

    return
    {
        p.exitCode(), base::Text::replaceAll(std::string(p.readAllStandardOutput()), "\r\n", "\n"),
        std::string(p.readAllStandardError())
    };
}
