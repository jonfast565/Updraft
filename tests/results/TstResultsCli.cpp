// updraftctl against a fleet server in this process: `fleet results` and `push --wait` with their exit codes, the wait
// across a server restart, and the language and exact bytes of a pushed script.
#include "Output.h"
#include "Rig.h"
#include "support/Answered.h"
#include "support/Fetch.h"
#include "support/Operators.h"
#include "support/Process.h"
#include "support/Test.h"
#include "support/TestAdmin.h"
#include "support/Wait.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/fleet/CommandVerifier.h"

using namespace updraft;
using base::Json;
using base::Text;

class TstResultsCli
{
public:
    void exitCodesSayHowItWent()
    {
        Rig rig;

        rig.machines(3);

        const std::string cmd = rig.send(fleet::CommandAction::RunScript);

        rig.finish(cmd, 0, 0, "same\n");
        rig.finish(cmd, 1, 0, "same\n");
        rig.answer(cmd, 2, "applied", "started", false);

        Output output = rig.ctl({ "results", cmd, "--group" });

        UPDRAFT_COMPARE(output.code, 4);
        REQUIRE_MESSAGE(Text::contains(output.out, "PARTIAL: 2 of 3 finished, 1 running"), output.out);
        REQUIRE_MESSAGE(Text::contains(output.out, "== 2 machines printed the same ==\nweb0, web1\nsame\n"),
                        output.out);
        output = rig.ctl({ "results", cmd, "--wait", "--timeout", "1s" });
        UPDRAFT_COMPARE(output.code, 5);
        REQUIRE_MESSAGE(Text::contains(output.err, "stopped waiting"), output.err);
        REQUIRE(Text::contains(output.out, "PARTIAL"));
        rig.finish(cmd, 2, 0, "\x1b[31mother\n");
        output = rig.ctl({ "results", cmd, "--wait" });
        UPDRAFT_COMPARE(output.code, 0);
        REQUIRE_MESSAGE(Text::contains(output.out, "All 3 finished: 3 succeeded"), output.out);
        REQUIRE(!Text::contains(output.out, "\x1b"));
        REQUIRE(Text::contains(rig.ctl({ "results", cmd, "--raw" }).out, "\x1b[31mother"));
        rig.finish(cmd, 1, 7, "bad\n");
        output = rig.ctl({ "results", cmd, "--format", "json" });
        UPDRAFT_COMPARE(output.code, 3);

        const auto doc = Json::parse(output.out);

        REQUIRE_MESSAGE(doc, output.out);
        UPDRAFT_COMPARE((*doc)["summary"]["exit_codes"]["7"].asInt(), std::int64_t(1));
        UPDRAFT_COMPARE((*doc)["commands"][0]["action"].asString(), std::string("run-script"));
        UPDRAFT_COMPARE((*doc)["machines"].size(), std::size_t(3));

        const std::string file = rig.dir.path() + "/out.csv";

        output = rig.ctl({ "results", cmd, "--format", "csv", "--out", file });
        REQUIRE(output.out.empty());
        REQUIRE(Text::contains(output.err, "readable only by you"));
        REQUIRE(Text::contains(*base::Fs::readFile(file, 100000), "\"web2\""));
        UPDRAFT_COMPARE(rig.ctl({ "results", "cmd-none" }).code, 1);
        UPDRAFT_COMPARE(rig.ctl({ "results" }).code, 2);
        UPDRAFT_COMPARE(rig.ctl({ "results", cmd, "--format", "xml" }).code, 2);
        UPDRAFT_COMPARE(rig.ctl({ "results", cmd, "--wait", "--timeout", "soon" }).code, 2);
    }

    void everyActionHasResults()
    {
        Rig rig;

        rig.machines(3);

        const std::string packages = rig.send(fleet::CommandAction::Packages);
        const std::string install = rig.send(fleet::CommandAction::Install, "acme", "2.0.0");
        const std::string check = rig.send(fleet::CommandAction::CheckNow);

        for (int i = 0; i < 3; ++i)
        {
            rig.answer(check, i, "applied", "", true);
        }

        Output output = rig.ctl({ "results", check });

        UPDRAFT_COMPARE(output.code, 0);
        REQUIRE_MESSAGE(Text::contains(output.out, "Check now\nAll 3 finished: 3 succeeded"), output.out);
        rig.finish(packages, 0, 0, "htop 3.3\n");
        rig.finish(packages, 1, 0, "htop 3.3\n");
        rig.answer(packages, 2, "refused", "packages-off", true);
        output = rig.ctl({ "results", packages, "--group" });
        UPDRAFT_COMPARE(output.code, 4);
        REQUIRE_MESSAGE(Text::contains(output.out, "OS packages: install htop"), output.out);
        REQUIRE_MESSAGE(Text::contains(output.out, "1 machine: Refused (system packages are off there)"), output.out);

        const auto log = [&](int n, const std::string& state)
        {
            rig.report(Json()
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
            rig.answer(install, i, "applied", "", false);
            log(i, "running");
            rig.report(Json()
                           .set("type", "command_output")
                           .set("machine", Rig::id(i))
                           .set("command", install)
                           .set("seq", 1)
                           .set("stream", "out")
                           .set("data", "step\n"));
        }

        const auto open = [&](const std::string& id)
        {
            const Json all = *Json::parse(
                test::Fetch::run("GET", rig.url() + "/admin/commands", ::updraft::test::TestAdmin::kToken).body);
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
        rig.answer(install, 2, "refused", "held", true);
        UPDRAFT_COMPARE(open(install), 0);
        output = rig.ctl({ "results", install, "--group" });
        UPDRAFT_COMPARE(output.code, 3);
        REQUIRE_MESSAGE(Text::contains(output.out, "1 machine: Failed (rolled back)"), output.out);
        REQUIRE_MESSAGE(Text::contains(output.out, "All 3 finished: 1 succeeded, 1 failed, 1 refused"), output.out);
        output = rig.ctl({ "results", install });
        REQUIRE_MESSAGE(Text::contains(output.out, "step\n"), output.out);
        output = rig.ctl({ "results", packages, check }); // several commands at once
        REQUIRE_MESSAGE(Text::contains(output.out, "All 6 finished"), output.out);
    }

    // push --wait goes on while the server is away, and ends when the last machine has answered.
    void waitingSurvivesAServerRestart()
    {
        Rig rig;

        rig.machines(2);

        const std::string script = rig.dir.path() + "/fix";

        REQUIRE(base::Fs::writeFileAtomic(script, "#!/bin/bash\necho fixed\n"));

        test::Process process;

        process.setProcessEnvironment(rig.env);

        const test::Answered::Call call =
            test::Answered::yes(UPDRAFTCTL_EXE, rig.args(
            {
                "push", "--action", "run-script", "--script", script, "--all", "--key", rig.key(), "--wait",
                "--group-output"
            }));

        process.start(call.program, call.args);

        std::string cmd;

        const auto done = [&]
        {
            cmd = rig.onlyCommand();
            return !cmd.empty();
        };

        const bool sent = test::Wait::waitFor(done, 20000);

        REQUIRE_MESSAGE(sent, std::string(process.readAllStandardError()));
        rig.scripts.insert(cmd);
        rig.finish(cmd, 0, 0, "fixed\n");
        test::Wait::wait(3500); // seen at the next look, every 2 s
        rig.server.reset();
        test::Wait::wait(3000);
        REQUIRE(process.state() != test::Process::NotRunning);
        rig.start();
        rig.finish(cmd, 1, 0, "fixed\n");
        REQUIRE(process.waitForFinished(30000));

        const std::string out = Text::replaceAll(std::string(process.readAllStandardOutput()), "\r\n", "\n");
        const std::string err(process.readAllStandardError());

        REQUIRE_MESSAGE(process.exitCode() == 0, err);
        REQUIRE_MESSAGE(Text::contains(out, "== 2 machines printed the same ==\nweb0, web1\nfixed\n"), out);
        REQUIRE_MESSAGE(out.rfind("Script\n", 0) == 0, out); // nothing but the results on stdout
        REQUIRE_MESSAGE(Text::contains(err, "can't reach the fleet server"), err);
        REQUIRE_MESSAGE(Text::contains(err, "1 of 2 finished"), err);
    }

    // Without --interpreter the file decides, stderr says how, and the signed text is the file's, byte for byte.
    void aPushedScriptKeepsItsBytesAndFindsItsLanguage()
    {
        Rig rig;

        rig.machines(1);

        const auto push = [&](const std::string& name, const std::string& body, std::vector<std::string> more = {})
        {
            const std::string file = rig.dir.path() + "/" + name;

            REQUIRE(base::Fs::writeFileAtomic(file, body));

            std::vector<std::string> list
            {
                "push", "--action", "run-script", "--script", file, "--all", "--key", rig.key(), "--dry-run"
            };

            list.insert(list.end(), more.begin(), more.end());
            return rig.ctl(list);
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

            const auto verified =
                fleet::CommandVerifier::verify(Text::trimmed(o.out), test::Operators::trust({ &rig.pat }), ctx);

            REQUIRE_MESSAGE(verified.command, verified.error);
            REQUIRE(!verified.command->inClear());

            const auto opened = sealed_script::ScriptSealer::open(*verified.command, rig.pat.pair.secretKey, nullptr);

            REQUIRE(opened);
            return *opened;
        };

        const std::string odd = "a\r\nb\xC2\xA0 c\t\xE2\x80\xA8 \xF0\x9F\x98\x80  ";
        Output output = push("x.cmd", odd);

        UPDRAFT_COMPARE(script(output).interpreter, std::string("cmd"));
        UPDRAFT_COMPARE(script(output).body, odd);
        REQUIRE_MESSAGE(Text::contains(output.err, "running it as Windows batch (cmd) (cmd): it ends in .cmd"),
                        output.err);
        REQUIRE_MESSAGE(Text::contains(output.err, base::Crypto::sha256Hex(odd)), output.err);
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
        output = push("x.txt", "echo hi");
        UPDRAFT_COMPARE(output.code, 2);
        REQUIRE_MESSAGE(Text::contains(output.err, "--interpreter"), output.err);
        UPDRAFT_COMPARE(push("y", "#!/usr/bin/awk -f\n").code, 2);
        UPDRAFT_COMPARE(push("z.pl", "#!/bin/sh\necho\n", { "--interpreter", "perl" }).code, 2);
        REQUIRE(Text::contains(push("w.sh", "password=hunter22\n").err, "looks like it holds a password"));
    }
};

UPDRAFT_CASE(TstResultsCli, exitCodesSayHowItWent)
UPDRAFT_CASE(TstResultsCli, everyActionHasResults)
UPDRAFT_CASE(TstResultsCli, waitingSurvivesAServerRestart)
UPDRAFT_CASE(TstResultsCli, aPushedScriptKeepsItsBytesAndFindsItsLanguage)
