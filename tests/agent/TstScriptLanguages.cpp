// Every script language on the agent: real runs of the interpreters installed here (each reads back its own file, so
// the bytes are compared with the signed ones), the refusals that name a missing interpreter, and an agent that meets a
// language it does not know.
#include "Fixture.h"
#include "LooseRelay.h"
#include "Probe.h"
#include "ScriptLanguagesRun.h"
#include "support/Joined.h"
#include "support/SealedScripts.h"
#include "TestEngine.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_run/ScriptChunk.h"
#include "updraft/agent_run/ScriptRunner.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/script_text/ScriptLanguages.h"
#include "updraft/script_text/ScriptTemplate.h"

using agenttest::Fixture;
using fleet::Script;
using fleet::ScriptLanguages;

namespace
{

const std::string kOs = base::Platform::osName(base::Platform::currentOs());

ScriptLanguagesRun run(const Script& s)
{
    ScriptLanguagesRun scriptLanguagesRun;
    ScriptRunner::Options options;
    options.os = kOs;

    options.onChunk = [&scriptLanguagesRun](ScriptChunk c)
    {
        (c.stream == "out" ? scriptLanguagesRun.out : scriptLanguagesRun.err) += c.data;
    };

    scriptLanguagesRun.result = ScriptRunner::run(s, options);
    return scriptLanguagesRun;
}

const Probe kProbes[] =
{
    {
        "sh",
        "od -An -v -tx1 \"$0\" | tr -d ' \\n'; echo\nfor a in \"$@\"; do echo \"[$a]\"; done\n"
    },
    {
        "bash",
        "od -An -v -tx1 \"$0\" | tr -d ' \\n'; echo\nfor a in \"$@\"; do echo \"[$a]\"; done\n[[ -n $BASH_VERSION ]]\n"
    },
    {
        "zsh",
        "od -An -v -tx1 \"$0\" | tr -d ' \\n'; echo\nfor a in \"$@\"; do echo \"[$a]\"; done\n[[ -n $ZSH_VERSION ]]\n"
    },
    {
        "pwsh",
        "$b = [IO.File]::ReadAllBytes($PSCommandPath)\nWrite-Output (($b | ForEach-Object { $_.ToString('x2') }) -join '')\nforeach ($a in $args) { Write-Output \"[$a]\" }\n"
    },
    // Windows PowerShell prints in the console's code page unless told otherwise
    {
        "powershell",
        "[Console]::OutputEncoding = New-Object Text.UTF8Encoding $false\n$b = [IO.File]::ReadAllBytes($PSCommandPath)\nWrite-Output (($b | ForEach-Object { $_.ToString('x2') }) -join '')\nforeach ($a in $args) { Write-Output \"[$a]\" }\n"
    },
    {
        "python3",
        "import sys\nsys.stdout.reconfigure(encoding='utf-8')\nprint(open(__file__, 'rb').read().hex())\nfor a in sys.argv[1:]: print('[' + a + ']')\n"
    },
    {
        "perl",
        "open(my $f, '<:raw', $0) or die; local $/; print unpack('H*', <$f>), \"\\n\"; print \"[$_]\\n\" for @ARGV;\n"
    },
    {
        "ruby",
        "puts File.binread(__FILE__).unpack1('H*')\nARGV.each { |a| puts \"[#{a}]\" }\n"
    },
    {
        "node",
        "console.log(require('fs').readFileSync(__filename).toString('hex'))\nfor (const a of process.argv.slice(2)) console.log(`[${a}]`)\n"
    },
    {
        "osascript",
        "on run argv\nset p to POSIX path of (path to me)\nset out to do shell script \"od -An -v -tx1 \" & quoted form of p & \" | tr -d ' \\\\n'\"\n"
        "repeat with a in argv\nset out to out & linefeed & \"[\" & a & \"]\"\nend repeat\nreturn out\nend run\n"
    },
};

std::string machineHash(const AgentConfig& cfg)
{
    return agenttest::Fixture::machineHash(cfg);
}

fleet::Command scriptCommand(std::int64_t serial, const std::string& machine, const std::string& interpreter,
                             const std::string& body)
{
    fleet::Command command;
    command.id = "cmd-" + std::to_string(serial);
    command.serial = serial;
    command.issued = base::Time::now() - std::chrono::seconds(30);
    command.expires = command.issued + std::chrono::hours(1);
    command.action = fleet::CommandAction::RunScript;
    command.machines = { machine };
    command.script.interpreter = interpreter;
    command.script.body = body;

    return command;
}

}

class TstScriptLanguages
{
public:
    // What runs is the signed text, byte for byte, plus the byte order mark the table announces for PowerShell.
    void theFileThatRunsIsTheSignedText()
    {
        std::vector<std::string> ran;
        std::vector<std::string> absent;

        for (const Probe& p : kProbes)
        {
            if (ScriptLanguages::locate(p.id, kOs).empty())
            {
                absent.push_back(p.id);
                continue;
            }

            Script script;
            script.interpreter = p.id;
            const std::string comment = ScriptLanguages::find(p.id)->lineComment;
            script.body = std::string(p.body) + comment +
                          " tab\t nbsp\xC2\xA0 caf\xC3\xA9 \xF0\x9F\x98\x80 trailing  "; // and no newline at the end
            script.args = { "two words", "$(x);", "caf\xC3\xA9" };
            const ScriptLanguagesRun result = run(script);
            const std::string wanted = base::Crypto::toHex(ScriptLanguages::fileBytes(p.id, script.body)) +
                                       "\n[two words]\n[$(x);]\n[caf\xC3\xA9]\n";

            REQUIRE_MESSAGE(result.result.started, p.id);
            REQUIRE_MESSAGE(result.result.exitCode == 0, (std::string(p.id) + ": " + result.err));
            REQUIRE_MESSAGE(base::Text::replaceAll(result.out, "\r\n", "\n") == wanted,
                            (std::string(p.id) + ": " + result.out));
            ran.push_back(p.id);
        }

        MESSAGE("ran: " << base::Text::join(ran, " ") << "; not installed here: " << base::Text::join(absent, " "));
        REQUIRE(!ran.empty());
    }

    void everyTemplateRuns()
    {
        for (const fleet::ScriptTemplate& t : fleet::ScriptTemplate::all())
        {
            if (ScriptLanguages::locate(t.interpreter, kOs).empty())
            {
                continue;
            }

            if (t.name == "Service state")
            {
                continue; // asks for a service that need not be there
            }

            if (t.name == "Prepare a Linux desktop for remote control")
            {
                continue; // installs packages: never on the machine that tests
            }

            Script script;
            script.interpreter = t.interpreter;
            script.body = t.body;

            if (t.name == "Free disk space")
            {
                script.args = { "100" };
            }

            if (t.name == "Loop over arguments")
            {
                script.args = { "sh", "no-such-program" };
            }

            const ScriptLanguagesRun result = run(script);

            REQUIRE_MESSAGE(result.result.exitCode == 0, (t.interpreter + " " + t.name + ": " + result.err));
            REQUIRE_MESSAGE(!result.out.empty(), (t.interpreter + " " + t.name));
        }
    }

    void aMissingInterpreterHasACodeThatNamesIt()
    {
        UPDRAFT_COMPARE(ScriptRunner::missing("osascript", "linux"), std::string("no-applescript"));
        UPDRAFT_COMPARE(ScriptRunner::missing("cmd", "macos"), std::string("no-cmd"));
        UPDRAFT_COMPARE(ScriptRunner::missing("bash", "windows"),
                        std::string("no-bash")); // System32's bash.exe is WSL's
        UPDRAFT_COMPARE(ScriptRunner::missing("lua", "macos"), std::string("interpreter"));
#ifndef _WIN32
        UPDRAFT_COMPARE(ScriptRunner::missing("sh", "macos"), std::string());
#endif
    }

    // The owner's switches come first and are unchanged: a language that is not listed is refused as before, one that
    // is listed but not here is refused by name, and nothing runs in either case.
    void theEngineRefusesBeforeAnythingRuns()
    {
        LooseRelay relay;

        REQUIRE(relay.start());

        Fixture fixture;
        std::string why;

        REQUIRE(fixture.init());
        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        AgentConfig cfg = fixture.config();
        cfg.report.url = relay.url();
        cfg.report.commands = true;
        cfg.scripts.enabled = true;
        cfg.scripts.interpreters = { "sh", kOs == "windows" ? "zsh" : "cmd" };
        const std::string me = machineHash(cfg);
        const std::string mark = fixture.root + "/ran";
        const auto key = base::Crypto::generateKeyPair();

        ::updraft::test::Joined::in(cfg.stateDir, me, key);

        const auto offer = [&](std::int64_t serial, const std::string& interpreter)
        {
            fleet::Command command = scriptCommand(serial, me, interpreter, "touch '" + mark + "'\n");
            command.account = fixture.publisher.id();

            relay.offer(fixture.sign(
                ::updraft::test::SealedScripts::of(command, { { me, key.publicKey } }, fixture.keys.secretKey)));
        };

        // "lua" is to this agent what perl is to one from before it: correctly signed, and a language it has never
        // heard of
        offer(11, "lua");
        offer(12, "perl");
        offer(13, cfg.scripts.interpreters[1]);

        TestEngine engine(cfg);

        REQUIRE_MESSAGE(engine.start(&why), why);

        const std::string absent = ScriptLanguages::find(cfg.scripts.interpreters[1])->missingCode;
        auto last = std::chrono::steady_clock::now() - std::chrono::seconds(1);

        const auto done = [&]
        {
            // each check asks the relay for commands
            if (std::chrono::steady_clock::now() - last > std::chrono::milliseconds(300))
            {
                engine.checkNow();
                last = std::chrono::steady_clock::now();
            }

            return base::Text::contains(relay.received(), absent);
        };

        const bool answered = ::updraft::test::Wait::waitFor(done, 20000);

        REQUIRE_MESSAGE(answered, relay.received());

        const std::string all = relay.received();

        const auto resultOf = [&](const std::string& id)
        {
            for (const std::string& body : base::Text::split(all, '\n'))
            {
                const auto doc = base::Json::parse(body);

                if (!doc)
                {
                    continue;
                }

                for (const base::Json& r : (*doc)["reports"].array())
                {
                    if (r["type"].asString() == "command_result" && r["command"].asString() == id)
                    {
                        return r["outcome"].asString() + " " + r["code"].asString();
                    }
                }
            }

            return std::string("nothing");
        };

        UPDRAFT_COMPARE(resultOf("cmd-11"),
                        std::string("refused script")); // a language it does not know: it can open it, but not read it
        UPDRAFT_COMPARE(resultOf("cmd-12"),
                        std::string("refused interpreter")); // a new language is never allowed silently
        UPDRAFT_COMPARE(resultOf("cmd-13"), "refused " + absent);
        REQUIRE(!base::Fs::existsAny(mark));

        bool logged = false;

        for (const base::Json& h : engine.history(100))
        {
            logged = logged || base::Text::contains(h["message"].asString(), "unknown script interpreter");
        }

        REQUIRE(logged);
    }

    // An unknown language does not use up its serial, so the same command still counts once the agent is updated.
    void anUnknownLanguageIsRefusedWhole()
    {
        const auto somebody = test::Operator::everything();

        const fleet::CommandContext ctx
        {
            "abcdef0123456789",
            {},
            base::Time::now(),
            {},
            {}
        };

        const auto verified =
            fleet::CommandVerifier::verify(test::Operators::sign(scriptCommand(5, ctx.machineId, "lua", "x"), somebody),
                                           test::Operators::trust({ &somebody }), ctx);

        REQUIRE(!verified.command);
        REQUIRE(!verified.notForThisMachine);
        UPDRAFT_COMPARE(verified.error, std::string("unknown script interpreter"));
    }
};

UPDRAFT_CASE(TstScriptLanguages, theFileThatRunsIsTheSignedText)
UPDRAFT_CASE(TstScriptLanguages, everyTemplateRuns)
UPDRAFT_CASE(TstScriptLanguages, aMissingInterpreterHasACodeThatNamesIt)
UPDRAFT_CASE(TstScriptLanguages, theEngineRefusesBeforeAnythingRuns)
UPDRAFT_CASE(TstScriptLanguages, anUnknownLanguageIsRefusedWhole)
