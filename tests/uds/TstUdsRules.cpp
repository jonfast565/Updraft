// What a script's text may become: a value stays one word of a command line, an answer leads nowhere it shouldn't, and
// no script removes a folder of the system. Those folders are only ever compared as text here; every script that runs
// changes nothing outside a temporary folder of its own, also when a rule under test does not hold.
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/RunResult.h"
#include "updraft/uds/Strings.h"
#include "updraft/uds/SystemFolders.h"
#include "updraft/uds/Target.h"

#include <filesystem>
#include <map>
#include <set>

using namespace updraft;
using namespace updraft::uds;
using base::Process;
using Words = std::vector<std::string>;

class TstUdsRules
{
    static Strings::Lookup from(std::map<std::string, std::string> v)
    {
        return [v = std::move(v)](const std::string& n)
        {
            const auto it = v.find(n);

            return it == v.end() ? std::nullopt : std::optional<std::string>(it->second);
        };
    }

    static Words words(const std::string& raw, const std::string& value)
    {
        const auto line = Strings::interpolateCommand(raw, from({ { "V", value } }), nullptr);

        REQUIRE(line);
        return Process::splitCommand(*line);
    }

    // Runs a script in a sandbox; `answer` is what a person typed for $ANSWER. $TEMP is <root>/tmp.
    struct Run
    {
        explicit Run(const std::string& body, const std::string& answer)
        {
            CompileOptions options;
            options.target = *Target::parse(kHere);
            const auto compiled = compileSource(
                "t.uds",
                "Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"$APPDIR/t\"\nVar ANSWER\nVar OTHER\nSection \"s\"\n" +
                    body + "\nSectionEnd\n",
                options);
            const std::string why =
                compiled.diagnostics.empty() ? std::string() : compiled.diagnostics.front().toString();

            REQUIRE_MESSAGE(compiled.ok(), why.c_str());
            REQUIRE(dir.isValid());
            root = std::filesystem::canonical(dir.path()).string();

            RunOptions runOptions;
            runOptions.system = SystemContext::sandbox(root);
            runOptions.instDir = root + "/app";
            runOptions.backupDir = root + "/backup";
            runOptions.presetVars["ANSWER"] = answer;

            for (const char* f : { "/victim/a.txt", "/data/mine/b.txt", "/data/other/c.txt", "/app/d.txt" })
            {
                REQUIRE(test::writeFile(root + f, f));
            }

            result = Interpreter::run(*compiled.program, runOptions);
        }

        bool there(const std::string& p) const { return base::Fs::existsAny(root + p); }
#ifdef __APPLE__
        static constexpr const char* kHere = "macos-arm64";
#elif defined(_WIN32)
        static constexpr const char* kHere = "windows-x64";
#else
        static constexpr const char* kHere = "linux-x64";
#endif
        test::TempDir dir;
        std::string root;
        RunResult result;
    };

public:
    void aValueStaysOneWord()
    {
        const std::string values[] =
        {
            "plain", "a b", "", "\"", "a\" --evil \"b", "\"\"", "\"\"\"", " ", "a\tb", "\\", "a\\", "x\" y", "\xC2\xA0",
            "\xE3\x80\x80z", "'q'", "$V", "a\nb"
        };

        for (const std::string& v : values)
        {
            REQUIRE_MESSAGE((words("run $V end", v) == Words{ "run", v, "end" }), v.c_str());
            REQUIRE_MESSAGE((words("run \"$V\" end", v) == Words{ "run", v, "end" }), v.c_str());
            REQUIRE_MESSAGE((words("run --x=$V end", v) == Words{ "run", "--x=" + v, "end" }), v.c_str());
            REQUIRE_MESSAGE((words("run \"--x=$V;y z\" end", v) == Words{ "run", "--x=" + v + ";y z", "end" }),
                            v.c_str());
            REQUIRE_MESSAGE((words("$V$V", v) == (v.empty() ? Words{} : Words{ v + v })),
                            v.c_str()); // the whole line is empty: no words
            REQUIRE_MESSAGE((words("\"$V\"", v) == Words{ v }), v.c_str());
            REQUIRE_MESSAGE((words("a \"\"$V b", v) == Words{ "a", v, "b" }), v.c_str());
        }
    }

    void windowsReadsTheSameWords()
    {
        // what reads the same stays as the script wrote it
        for (const char* same : { "\"C:\\A b\\x.exe\" \"%1\"", "x.exe /q", "", "\"\" y" })
        {
            UPDRAFT_COMPARE(Strings::windowsCommand(same), std::string(same));
        }

        UPDRAFT_COMPARE(Strings::windowsCommand("\"C:\\A b\"\\x.exe /q"), std::string("\"C:\\A b\\x.exe\" /q"));
        UPDRAFT_COMPARE(Strings::windowsCommand("\"a\"\"\" --evil b\""), std::string("\"a\\\" --evil b\""));
        UPDRAFT_COMPARE(Strings::windowsCommand("\"C:\\A b\\\" y"), std::string("\"C:\\A b\\\\\" y"));
        UPDRAFT_COMPARE(Strings::windowsCommand("\"a\"b %1"), std::string("ab \"%1\""));
    }

    void batchFilesTakeNoOddValues()
    {
        const auto problem = [](const std::string& raw, const std::string& v)
        {
            const auto one = from({ { "V", v } });

            return Strings::batchProblem(raw, *Strings::interpolateCommand(raw, one, nullptr), one);
        };

        for (const char* p :
        {
            "setup.bat $V", "\"C:/x y/Setup.CMD\" \"$V\"", "cmd /c echo $V", "C:\\Windows\\System32\\cmd.exe /c $V"
        })
        {
            for (const char* bad : { "a&calc", "%PATH%", "a|b", "a\"b", "x^y", "a>b", "a\nb" })
            {
                REQUIRE_MESSAGE(!problem(p, bad).empty(), p);
            }

            REQUIRE_MESSAGE(problem(p, "C:/Program Files/x").empty(), p);
        }

        REQUIRE(problem("setup.exe $V", "a&calc").empty());
    }

    void windowsProgramsComeFromTheSystem()
    {
        const std::set<std::string> files
        {
            "C:/Windows/System32/sc.exe", "C:/evil/sc.exe", "sc.exe", "./sc.exe", "bin/tool.exe", "C:/Tools/tool.exe",
            "C:/Windows/System32/WindowsPowerShell/v1.0/powershell.exe"
        };

        const auto find = [&](const std::string& name, const std::string& path)
        {
            const auto isFile = [&](const std::string& f)
            {
                return files.count(f) > 0;
            };

            return Process::windowsProgram(name, "C:\\Windows\\System32", path, isFile);
        };

        UPDRAFT_COMPARE(find("sc", "C:\\evil"), std::string("C:/Windows/System32/sc.exe"));
        UPDRAFT_COMPARE(find("sc.exe", "C:\\evil"), std::string("C:/Windows/System32/sc.exe"));
        UPDRAFT_COMPARE(find("tool", ".;bin;;C:\\Tools"), std::string("C:/Tools/tool.exe"));
        UPDRAFT_COMPARE(find("powershell", ""),
                        std::string("C:/Windows/System32/WindowsPowerShell/v1.0/powershell.exe"));
        UPDRAFT_COMPARE(find("nothing", ".;bin"), std::string());
        UPDRAFT_COMPARE(find("", "C:\\evil"), std::string());
    }

    void systemFoldersAreKnown() // names only
    {
        for (const char* p :
        {
            "/", "", "/usr", "/usr/bin", "/usr/local", "/etc", "/etc/", "/home", "/home/ann", "/Users/ann",
            "/Users/ann/Library", "/Library", "/Applications", "/System/Library/x", "/opt", "C:/", "C:\\Windows",
            "c:/windows/system32/drivers", "D:/Program Files", "C:/Users/ann", "C:/Users/ann/AppData/Roaming",
            "C:/ProgramData", "/boot/home", "/boot/system", "/boot/system/non-packaged", "/Macintosh HD",
            "/Macintosh HD/System Folder/Extensions", "/bin/ls", "/private/var"
        })
        {
            REQUIRE_MESSAGE(SystemFolders::isOne(p), p);
        }

        for (const char* p :
             {
                 "/opt/acme", "/usr/local/acme", "/usr/share/acme", "/etc/acme", "/home/ann/.config/acme",
                 "/Applications/Acme.app", "/Users/ann/Library/Application Support/Acme", "C:/Program Files/Acme",
                 "C:/ProgramData/Acme", "C:/Users/ann/AppData/Roaming/Acme", "/boot/system/non-packaged/apps/Acme",
                 "/boot/home/config/settings/acme", "/Macintosh HD/Acme", "/var/lib/acme"
             })
        {
            REQUIRE_MESSAGE(!SystemFolders::isOne(p), p);
        }
    }

    void anAnswerLeadsNowhereElse()
    {
        for (const std::string op : { "RMDir /r", "Delete" })
        {
            const std::string file = op == "Delete" ? "/a.txt" : "";
            Run run(op + " \"$ANSWER" + file + "\"", "$TEMP/../victim");

            REQUIRE((!run.result.ok && run.there("/victim/a.txt")));

            Run copied("StrCpy $OTHER \"$ANSWER\"\n" + op + " \"$OTHER" + file + "\"", "$TEMP/../victim");

            REQUIRE((!copied.result.ok && copied.there("/victim/a.txt")));
        }

        Run up("RMDir /r \"$TEMP/../data/$ANSWER\"", "../victim");

        REQUIRE((!up.result.ok && up.there("/victim/a.txt")));

        Run all("RMDir /r \"$TEMP/../data/$ANSWER\"", "");

        REQUIRE((!all.result.ok && all.there("/data/other/c.txt")));

        Run moved("Rename \"$ANSWER\" \"$INSTDIR/x\"", "$TEMP/../victim");

        REQUIRE((!moved.result.ok && moved.there("/victim/a.txt")));
    }

    void anAnswerInItsOwnPlaceWorks()
    {
        Run below("RMDir /r \"$TEMP/../data/$ANSWER\"", "mine");

        REQUIRE_MESSAGE(below.result.ok, below.result.error.c_str());
        REQUIRE((!below.there("/data/mine") && below.there("/data/other/c.txt")));

        Run own("Delete \"$INSTDIR/$ANSWER\"", "d.txt");

        REQUIRE_MESSAGE(own.result.ok, own.result.error.c_str());
        REQUIRE(!own.there("/app/d.txt"));

        // a variable the script set anew is no answer any more
        Run anew("StrCpy $ANSWER \"$TEMP/../victim\"\nRMDir /r \"$ANSWER\"", "x");

        REQUIRE_MESSAGE(anew.result.ok, anew.result.error.c_str());
        REQUIRE(!anew.there("/victim"));
    }

    void commandsRunWithWholeValues()
    {
#ifndef _WIN32
        Run r("ExecCapture '/bin/echo \"[$ANSWER]\" end' $OTHER\nFileWrite \"$INSTDIR/n\" \"$OTHER\"", "a b\" c");

        REQUIRE_MESSAGE(r.result.ok, r.result.error.c_str());
        UPDRAFT_COMPARE(std::string(test::readAll(r.root + "/app/n")).substr(0, 12), std::string("[a b\" c] end"));

        // /words: the variable holds a command line, and the script says so
        Run run("StrCpy $OTHER '/bin/echo one two'\nExecCapture $OTHER $0 /words\nFileWrite \"$INSTDIR/n\" \"$0\"", "");

        REQUIRE_MESSAGE(run.result.ok, run.result.error.c_str());
        UPDRAFT_COMPARE(std::string(test::readAll(run.root + "/app/n")).substr(0, 7), std::string("one two"));
#endif
    }
};

UPDRAFT_CASE(TstUdsRules, aValueStaysOneWord)
UPDRAFT_CASE(TstUdsRules, windowsReadsTheSameWords)
UPDRAFT_CASE(TstUdsRules, batchFilesTakeNoOddValues)
UPDRAFT_CASE(TstUdsRules, windowsProgramsComeFromTheSystem)
UPDRAFT_CASE(TstUdsRules, systemFoldersAreKnown)
UPDRAFT_CASE(TstUdsRules, anAnswerLeadsNowhereElse)
UPDRAFT_CASE(TstUdsRules, anAnswerInItsOwnPlaceWorks)
UPDRAFT_CASE(TstUdsRules, commandsRunWithWholeValues)
