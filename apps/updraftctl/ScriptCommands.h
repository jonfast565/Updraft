// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptCommands.h                                                                    |
// | Description: compile, lint, grammar, package, inspect, run, uninstall: the script developer's    |
// |              commands.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Cli.h"
#include "TraceHost.h"
#include "updraft/base/Json.h"
#include "updraft/package/BuildOptions.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Diagnostic.h"
#include "updraft/uds/Program.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/RunResult.h"

#include <cstdio>
#include <cstdlib>
#include <optional>

using namespace updraft;

// compile, lint, grammar, package, inspect, run, uninstall: the script developer's commands.
class ScriptCommands
{
    static constexpr int kFail = 1;
    static constexpr std::size_t kMaxInput = std::size_t(256) << 20;

public:
    static int compile(const std::vector<std::string>& args);

    static int lint(const std::vector<std::string>& args);

    static int grammar(const std::vector<std::string>& args);

    static int package(const std::vector<std::string>& args);

    static int inspect(const std::vector<std::string>& args);

    static int run(const std::vector<std::string>& args);

    static int uninstall(const std::vector<std::string>& args);

private:
    // [{file, line, col, severity, message, includedFrom}]; the exit code is as without --json
    static base::Json diagnosticsJson(const std::vector<uds::Diagnostic>& d);

    static int inspectPackage(const std::string& path);

    static int inspectScript(const std::string& path);

    static void addRunOptions(Cli* cli);

    static uds::RunOptions runOptions(const Cli& c);

    // package --uninstall: the compiled script, "" when there is none; nullopt after saying what is wrong with it.
    static std::optional<std::string> uninstallScript(const Cli& cli, const uds::CompileOptions& options);

    // package --level and --compression, for a package of this platform.
    static int readBuildOptions(const Cli& cli, const std::string& platform, pkg::BuildOptions* options);

    static std::vector<std::string> nonEmpty(std::vector<std::string> v)
    {
        std::erase(v, std::string());
        return v;
    }

    // --trace, --trace-json, --break-on-fail and --set (values given here are known, and masked, before the run).
    static int traceOptions(const Cli& c, const uds::Program& program, uds::RunOptions* ro, TraceHost* host);

    static void report(const uds::RunResult& r);
};
