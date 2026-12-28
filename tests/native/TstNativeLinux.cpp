// Native Linux: shortcuts and RegisterFileAssoc /default against the real XDG tools (xdg-mime, update-mime-database),
// in a temporary home (HOME / XDG_CONFIG_HOME / XDG_DATA_HOME point into it), so the user's own settings are untouched.
// Not yet run: written for the CI Ubuntu runner. Skipped when xdg-mime is not installed.
#include "support/Env.h"
#include "support/File.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/RunResult.h"
#include "updraft/uds/Target.h"

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::uds;

class TstNativeLinux
{
    test::TempDir m_dir;
    std::string home;

    base::Environment xdgEnv() const
    {
        base::Environment environment = base::Environment::system();

        environment.insert("HOME", home);
        environment.insert("XDG_CONFIG_HOME", home + "/.config");
        environment.insert("XDG_DATA_HOME", home + "/.local/share");
        environment.insert("XDG_CURRENT_DESKTOP",
                           "X-Generic"); // xdg-mime's generic code path: it reads mimeapps.list itself
        return environment;
    }

    std::string xdgMime(const std::vector<std::string>& args) const
    {
        base::Process::Options options;
        options.environment = xdgEnv();
        options.timeoutMs = 30000;

        return base::Text::trimmed(base::Process::run("xdg-mime", args, options).output);
    }

    SystemContext system() const
    {
        SystemContext context = SystemContext::host();
        context.home = home;
        context.appData = home + "/.config";
        context.localAppData = home + "/.local/share";
        context.desktop = home + "/Desktop";
        context.startMenuPrograms = home + "/.local/share/applications";

        return context;
    }

    static Program compile(const std::string& src)
    {
        CompileOptions options;
        options.target = *Target::parse("linux-x64");
        const auto compiled = compileSource("native.uds", src, options);

        if (!compiled.ok())
        {
            std::fprintf(stderr, "%s\n",
                         compiled.diagnostics.empty() ? "" : compiled.diagnostics.front().toString().c_str());
            return {};
        }

        return *compiled.program;
    }

    static bool write(const std::string& path, std::string_view text) { return base::Fs::writeFileAtomic(path, text); }

public:
    TstNativeLinux()
    {
        if (base::Process::findExecutable("xdg-mime").empty())
        {
            UPDRAFT_SKIP("xdg-mime (xdg-utils) is not installed");
        }

        REQUIRE(m_dir.isValid());
        home = m_dir.path();

        // the tools below run as child processes of the ops: they must see the temporary home too
        test::Env::set("XDG_CONFIG_HOME", home + "/.config");
        test::Env::set("XDG_DATA_HOME", home + "/.local/share");
    }

    void menuEntryAndDefaultAppAreRealAndRestored()
    {
        // an app the user had chosen before
        REQUIRE(base::Fs::makeDirs(home + "/.local/share/applications"));
        REQUIRE(write(
            home + "/.local/share/applications/other-viewer.desktop",
            "[Desktop Entry]\nType=Application\nName=Other\nExec=true %f\nMimeType=application/x-updrafttest;\n"));
        REQUIRE(base::Fs::makeDirs(home + "/.config"));
        REQUIRE(write(home + "/.config/mimeapps.list",
                      "[Default Applications]\napplication/x-updrafttest=other-viewer.desktop;\n"));
        UPDRAFT_COMPARE(xdgMime({ "query", "default", "application/x-updrafttest" }),
                        std::string("other-viewer.desktop"));

        const Program program =
            compile("Product \"updrafttest\"\nName \"Updraft Test\"\nVersion \"1.0.0\"\nSection \"s\" S /required\n"
                    "  CreateShortcut \"$SMPROGRAMS/Updraft Test\" \"$INSTDIR/tool\" /desc \"Test\"\n"
                    "  RegisterFileAssoc \".updrafttest\" \"$INSTDIR/tool\" /desc \"Updraft test file\" /default\n"
                    "SectionEnd\n");
        RunOptions options;
        options.system = system();
        options.instDir = home + "/app";
        options.backupDir = home + "/backup";

        REQUIRE((base::Fs::makeDirs(options.instDir) &&
                 write(options.instDir + "/tool",
                       "#!/bin/sh\n"))); // xdg-mime passes over an entry whose program isn't there
        std::filesystem::permissions(base::Fs::path(options.instDir + "/tool"), std::filesystem::perms::owner_all);

        const RunResult result = Interpreter::run(program, options);

        REQUIRE_MESSAGE(result.ok, result.error.c_str());
        REQUIRE(test::File::exists(home + "/.local/share/applications/Updraft Test.desktop"));
        UPDRAFT_COMPARE(xdgMime({ "query", "default", "application/x-updrafttest" }),
                        std::string("updrafttest.updrafttest.desktop"));

        // update-mime-database ran: a file with the extension is recognised as the new type
        REQUIRE(write(home + "/sample.updrafttest", "x"));
        UPDRAFT_COMPARE(xdgMime({ "query", "filetype", home + "/sample.updrafttest" }),
                        std::string("application/x-updrafttest"));

        options.backupDir = home + "/backup2";

        const RunResult runResult = Interpreter::uninstall(program, result.installLog, options);

        REQUIRE_MESSAGE(runResult.ok, runResult.error.c_str());
        UPDRAFT_COMPARE(xdgMime({ "query", "default", "application/x-updrafttest" }),
                        std::string("other-viewer.desktop"));
        REQUIRE(!test::File::exists(home + "/.local/share/applications/Updraft Test.desktop"));
        REQUIRE(!test::File::exists(home + "/.local/share/applications/updrafttest.updrafttest.desktop"));
    }
};

UPDRAFT_CASE(TstNativeLinux, menuEntryAndDefaultAppAreRealAndRestored)
