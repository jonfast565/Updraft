// updraftctl against a fleet server in this process: `fleet results` and `push --wait` with their exit codes, the wait across
// a server restart, and the language and exact bytes of a pushed script.
#include "../support/Answered.h"
#include "TestUtil.h"
#include "FleetServer.h"
#include "SealedScripts.h"
#include "TestMachines.h"
#include "Vouching.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"

#include "ChildProcess.h"
#include "Fetch.h"
#include "Files.h"
#include "Operators.h"
#include "Test.h"

#include <memory>
#include <set>

using namespace updraft;
using base::Json;
using base::Text;

namespace
{

struct Output
{
    int code;
    std::string out, err;
};

class Rig
{
public:
    test::TempDir dir;
    test::Operator pat = test::Operator::everything("Pat");
    test::TestFleet fleet = test::Operators::fleet({ &pat });
    base::Environment env = base::Environment::system();
    std::unique_ptr<FleetServer> server;
    std::uint16_t port = 0;
    std::int64_t serial = 0;
    int known = 0;                         // machines that have reported
    mutable std::set<std::string> scripts; // whose output is encrypted

    Rig()
    {
        REQUIRE(base::Fs::writeFileAtomic(key(), base::Crypto::toBase64(pat.pair.secretKey)));
        fleet.account(pat.id()).may.emplace_back(Right::kEnrol);
        fleet.tell(dir.path(), &env);
        start();
    }

    std::string key() const { return dir.path() + "/key"; }

    void start()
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

    std::string url() const { return "http://127.0.0.1:" + std::to_string(port); }

    static std::string id(int n) { return "00112233aabbcc0" + std::to_string(n); }

    void report(const Json& entry) const
    {
        Json list = Json::Array{};
        list.push(entry);
        const auto a =
            test::Fetch::run("POST", url() + "/v1/report", "", Json().set("reports", std::move(list)).dump());
        REQUIRE_MESSAGE(a.status == 200, a.body);
        REQUIRE_MESSAGE((*Json::parse(a.body))["accepted"].asInt() == 1, a.body);
    }

    void machines(int n)
    {
        known = n;

        for (int i = 0; i < n; ++i)
        {
            report(*Json::parse(R"({"type":"telemetry","machine":")" + id(i) +
                                R"(","platform":"linux-x64","agent":"1.0","label":"web)" + std::to_string(i) +
                                R"(","facts":{}})"));
        }

        for (int i = 0; i < n; ++i)
        {
            test::Vouching::by(fleet, pat, *server, id(i));
        }
    }

    std::string send(fleet::CommandAction action, const std::string& product = {}, const std::string& version = {})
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

    void finish(const std::string& command, int n, int exitCode, const std::string& text) const
    {
        const Json head = Json().set("machine", id(n)).set("command", command);
        Json r = head;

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
                   .set("checks", Json(Json::Array{})));
    }

    void answer(const std::string& command, int n, const std::string& outcome, const std::string& code,
                bool final) const
    {
        report(Json()
                   .set("type", "command_result")
                   .set("machine", id(n))
                   .set("command", command)
                   .set("outcome", outcome)
                   .set("code", code)
                   .set("final", final));
    }

    std::vector<std::string> args(std::vector<std::string> a) const
    {
        if (a[0] == "results")
        {
            a.insert(a.begin() + 1, { "--key", key() });
        }

        a.insert(a.begin(), "fleet");
        a.insert(a.end(), { "--server", url(), "--token-file", ::updraft::test::tokenFile("admin") });
        return a;
    }

    Output ctl(std::vector<std::string> a) const
    {
        test::Process p;
        p.setProcessEnvironment(env);
        const test::Answered::Call c = test::Answered::yes(UPDRAFTCTL_EXE, args(std::move(a)));
        p.start(c.program, c.args);
        REQUIRE(p.waitForFinished(60000));

        return
        {
            p.exitCode(), Text::replaceAll(std::string(p.readAllStandardOutput()), "\r\n", "\n"),
            std::string(p.readAllStandardError())
        };
    }

    std::string onlyCommand() const // the newest one the server has
    {
        const auto a = test::Fetch::run("GET", url() + "/admin/commands", "admin");
        return (*Json::parse(a.body))["commands"][0]["id"].asString();
    }
};

} // namespace

class TstResultsCli
{
public:
    void exitCodesSayHowItWent()
    {
        Rig r;
        r.machines(3);
        const std::string cmd = r.send(fleet::CommandAction::RunScript);
        r.finish(cmd, 0, 0, "same\n");
        r.finish(cmd, 1, 0, "same\n");
        r.answer(cmd, 2, "applied", "started", false);
        Output o = r.ctl({ "results", cmd, "--group" });
        UPDRAFT_COMPARE(o.code, 4);
        REQUIRE_MESSAGE(Text::contains(o.out, "PARTIAL: 2 of 3 finished, 1 running"), o.out);
        REQUIRE_MESSAGE(Text::contains(o.out, "== 2 machines printed the same ==\nweb0, web1\nsame\n"), o.out);
        o = r.ctl({ "results", cmd, "--wait", "--timeout", "1s" });
        UPDRAFT_COMPARE(o.code, 5);
        REQUIRE_MESSAGE(Text::contains(o.err, "stopped waiting"), o.err);
        REQUIRE(Text::contains(o.out, "PARTIAL"));
        r.finish(cmd, 2, 0, "\x1b[31mother\n");
        o = r.ctl({ "results", cmd, "--wait" });
        UPDRAFT_COMPARE(o.code, 0);
        REQUIRE_MESSAGE(Text::contains(o.out, "All 3 finished: 3 succeeded"), o.out);
        REQUIRE(!Text::contains(o.out, "\x1b"));
        REQUIRE(Text::contains(r.ctl({ "results", cmd, "--raw" }).out, "\x1b[31mother"));
        r.finish(cmd, 1, 7, "bad\n");
        o = r.ctl({ "results", cmd, "--format", "json" });
        UPDRAFT_COMPARE(o.code, 3);
        const auto doc = Json::parse(o.out);
        REQUIRE_MESSAGE(doc, o.out);
        UPDRAFT_COMPARE((*doc)["summary"]["exit_codes"]["7"].asInt(), std::int64_t(1));
        UPDRAFT_COMPARE((*doc)["commands"][0]["action"].asString(), std::string("run-script"));
        UPDRAFT_COMPARE((*doc)["machines"].size(), std::size_t(3));
        const std::string file = r.dir.path() + "/out.csv";
        o = r.ctl({ "results", cmd, "--format", "csv", "--out", file });
        REQUIRE(o.out.empty());
        REQUIRE(Text::contains(o.err, "readable only by you"));
        REQUIRE(Text::contains(*base::Fs::readFile(file, 100000), "\"web2\""));
        UPDRAFT_COMPARE(r.ctl({ "results", "cmd-none" }).code, 1);
        UPDRAFT_COMPARE(r.ctl({ "results" }).code, 2);
        UPDRAFT_COMPARE(r.ctl({ "results", cmd, "--format", "xml" }).code, 2);
        UPDRAFT_COMPARE(r.ctl({ "results", cmd, "--wait", "--timeout", "soon" }).code, 2);
    }

    void everyActionHasResults()
    {
        Rig r;
        r.machines(3);
        const std::string packages = r.send(fleet::CommandAction::Packages),
                          install = r.send(fleet::CommandAction::Install, "acme", "2.0.0"),
                          check = r.send(fleet::CommandAction::CheckNow);

        for (int i = 0; i < 3; ++i)
        {
            r.answer(check, i, "applied", "", true);
        }

        Output o = r.ctl({ "results", check });
        UPDRAFT_COMPARE(o.code, 0);
        REQUIRE_MESSAGE(Text::contains(o.out, "Check now\nAll 3 finished: 3 succeeded"), o.out);
        r.finish(packages, 0, 0, "htop 3.3\n");
        r.finish(packages, 1, 0, "htop 3.3\n");
        r.answer(packages, 2, "refused", "packages-off", true);
        o = r.ctl({ "results", packages, "--group" });
        UPDRAFT_COMPARE(o.code, 4);
        REQUIRE_MESSAGE(Text::contains(o.out, "OS packages: install htop"), o.out);
        REQUIRE_MESSAGE(Text::contains(o.out, "1 machine: Refused (system packages are off there)"), o.out);
        const auto log = [&](int n, const std::string& state)
        {
            r.report(Json()
                         .set("type", "install_log")
                         .set("machine", Rig::id(n))
                         .set("log", install)
                         .set("product", "acme")
                         .set("version", "2.0.0")
                         .set("kind", "update")
                         .set("state", state)
                         .set("bytes", 5)
                         .set("truncated", false));
        };

        for (int i = 0; i < 2; ++i)
        {
            r.answer(install, i, "applied", "", false);
            log(i, "running");
            r.report(Json()
                         .set("type", "command_output")
                         .set("machine", Rig::id(i))
                         .set("command", install)
                         .set("seq", 1)
                         .set("stream", "out")
                         .set("data", "step\n"));
        }

        const auto open = [&](const std::string& id)
        {
            const Json all = *Json::parse(test::Fetch::run("GET", r.url() + "/admin/commands", "admin").body);
            for (const Json& c : all["commands"].array())
            {
                if (c["id"].asString() == id)
                {
                    return int(c["open"].asInt(-1));
                }
            }

            return -1;
        };

        UPDRAFT_COMPARE(open(install), 2);
        UPDRAFT_COMPARE(open(check), 0);
        log(0, "succeeded");
        log(1, "rolledback");
        r.answer(install, 2, "refused", "held", true);
        UPDRAFT_COMPARE(open(install), 0);
        o = r.ctl({ "results", install, "--group" });
        UPDRAFT_COMPARE(o.code, 3);
        REQUIRE_MESSAGE(Text::contains(o.out, "1 machine: Failed (rolled back)"), o.out);
        REQUIRE_MESSAGE(Text::contains(o.out, "All 3 finished: 1 succeeded, 1 failed, 1 refused"), o.out);
        o = r.ctl({ "results", install });
        REQUIRE_MESSAGE(Text::contains(o.out, "step\n"), o.out);
        o = r.ctl({ "results", packages, check }); // several commands at once
        REQUIRE_MESSAGE(Text::contains(o.out, "All 6 finished"), o.out);
    }

    // push --wait goes on while the server is away, and ends when the last machine has answered.
    void waitingSurvivesAServerRestart()
    {
        Rig r;
        r.machines(2);
        const std::string script = r.dir.path() + "/fix";
        REQUIRE(base::Fs::writeFileAtomic(script, "#!/bin/bash\necho fixed\n"));
        test::Process p;
        p.setProcessEnvironment(r.env);
        const test::Answered::Call c =
            test::Answered::yes(UPDRAFTCTL_EXE, r.args(
            {
                "push", "--action", "run-script", "--script", script, "--all", "--key", r.key(), "--wait",
                "--group-output"
            }));
        p.start(c.program, c.args);
        std::string cmd;
        const bool sent = test::Wait::waitFor(
            [&]
            {
                cmd = r.onlyCommand();
                return !cmd.empty();
            },
            20000);
        REQUIRE_MESSAGE(sent, std::string(p.readAllStandardError()));
        r.scripts.insert(cmd);
        r.finish(cmd, 0, 0, "fixed\n");
        test::Wait::wait(3500); // seen at the next look, every 2 s
        r.server.reset();
        test::Wait::wait(3000);
        REQUIRE(p.state() != test::Process::NotRunning);
        r.start();
        r.finish(cmd, 1, 0, "fixed\n");
        REQUIRE(p.waitForFinished(30000));
        const std::string out = Text::replaceAll(std::string(p.readAllStandardOutput()), "\r\n", "\n"),
                          err(p.readAllStandardError());
        REQUIRE_MESSAGE(p.exitCode() == 0, err);
        REQUIRE_MESSAGE(Text::contains(out, "== 2 machines printed the same ==\nweb0, web1\nfixed\n"), out);
        REQUIRE_MESSAGE(out.rfind("Script\n", 0) == 0, out); // nothing but the results on stdout
        REQUIRE_MESSAGE(Text::contains(err, "can't reach the fleet server"), err);
        REQUIRE_MESSAGE(Text::contains(err, "1 of 2 finished"), err);
    }

    // Without --interpreter the file decides, stderr says how, and the signed text is the file's, byte for byte.
    void aPushedScriptKeepsItsBytesAndFindsItsLanguage()
    {
        Rig r;
        r.machines(1);
        const auto push = [&](const std::string& name, const std::string& body, std::vector<std::string> more = {})
        {
            const std::string file = r.dir.path() + "/" + name;
            REQUIRE(base::Fs::writeFileAtomic(file, body));

            std::vector<std::string> a
            {
                "push", "--action", "run-script", "--script", file, "--all", "--key", r.key(), "--dry-run"
            };

            a.insert(a.end(), more.begin(), more.end());
            return r.ctl(a);
        };

        const auto script = [&](const Output& o)
        {
            REQUIRE_MESSAGE(o.code == 0, o.err);

            const fleet::CommandContext ctx
            {
                Rig::id(0),
                {},
                base::Time::now(),
                {},
                {}
            };

            const auto v =
                fleet::CommandVerifier::verify(Text::trimmed(o.out), test::Operators::trust({ &r.pat }), ctx);
            REQUIRE_MESSAGE(v.command, v.error);
            REQUIRE(!v.command->inClear());
            const auto opened = sealed_script::ScriptSealer::open(*v.command, r.pat.pair.secretKey, nullptr);
            REQUIRE(opened);
            return *opened;
        };

        const std::string odd = "a\r\nb\xC2\xA0 c\t\xE2\x80\xA8 \xF0\x9F\x98\x80  ";
        Output o = push("x.cmd", odd);
        UPDRAFT_COMPARE(script(o).interpreter, std::string("cmd"));
        UPDRAFT_COMPARE(script(o).body, odd);
        REQUIRE_MESSAGE(Text::contains(o.err, "running it as Windows batch (cmd) (cmd): it ends in .cmd"), o.err);
        REQUIRE_MESSAGE(Text::contains(o.err, base::Crypto::sha256Hex(odd)), o.err);
        UPDRAFT_COMPARE(script(push("x.sh", "#!/usr/bin/env python3\nprint(1)\n")).interpreter, std::string("python3"));
        UPDRAFT_COMPARE(script(push("x.pl", "print 1;")).interpreter, std::string("perl"));
        UPDRAFT_COMPARE(script(push("x.rb", "p 1")).interpreter, std::string("ruby"));
        UPDRAFT_COMPARE(script(push("x.js", "1")).interpreter, std::string("node"));
        UPDRAFT_COMPARE(script(push("x.ps1", "\xEF\xBB\xBF"
                                             "1"))
                            .body,
                        std::string("1"));                                                // the agent adds its own
        UPDRAFT_COMPARE(script(push("plain", "echo hi")).interpreter, std::string("sh")); // as before
        UPDRAFT_COMPARE(script(push("x.txt", "echo hi", { "--interpreter", "zsh" })).interpreter, std::string("zsh"));
        o = push("x.txt", "echo hi");
        UPDRAFT_COMPARE(o.code, 2);
        REQUIRE_MESSAGE(Text::contains(o.err, "--interpreter"), o.err);
        UPDRAFT_COMPARE(push("y", "#!/usr/bin/awk -f\n").code, 2);
        UPDRAFT_COMPARE(push("z.pl", "#!/bin/sh\necho\n", { "--interpreter", "perl" }).code, 2);
        REQUIRE(Text::contains(push("w.sh", "password=hunter22\n").err, "looks like it holds a password"));
    }
};

UPDRAFT_CASE(TstResultsCli, exitCodesSayHowItWent)
UPDRAFT_CASE(TstResultsCli, everyActionHasResults)
UPDRAFT_CASE(TstResultsCli, waitingSurvivesAServerRestart)
UPDRAFT_CASE(TstResultsCli, aPushedScriptKeepsItsBytesAndFindsItsLanguage)
