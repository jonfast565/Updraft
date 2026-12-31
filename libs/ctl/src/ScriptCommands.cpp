#include "ScriptCommands.h"

#include "Cli.h"
#include "Common.h"
#include "ConsoleHost.h"
#include "Grammar.h"
#include "Loaded.h"
#include "TraceHost.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/package/BuildOptions.h"
#include "updraft/package/Package.h"
#include "updraft/package/PackageInfo.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/RunResult.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iosfwd>
#include <iostream>

using namespace updraft;

int ScriptCommands::compile(const std::vector<std::string>& args)
{
    Cli cli("compile");

    Common::script(cli).add(Common::output("Output file (default: stdout)"));

    if (const int rc = cli.parse(args, 1, 1); rc != Cli::kContinue)
    {
        return rc;
    }

    uds::CompileOptions co;

    if (!Common::compileOptions(cli, &co))
    {
        return Cli::kUsage;
    }

    const auto compiled = uds::compileFile(cli.arg(0), co);

    Common::print(compiled.diagnostics);

    if (!compiled.ok())
    {
        return kFail;
    }

    const std::string json = compiled.program->toJson().dumpPretty();

    if (!cli.isSet("output"))
    {
        std::cout << json;
        return Cli::kOk;
    }

    return Common::write(cli.value("output"), json) ? Cli::kOk : kFail;
}

int ScriptCommands::lint(const std::vector<std::string>& args)
{
    Cli cli("lint");

    cli.add(Common::define())
        .add(Common::payload())
        .add({ "json", "", "Print the diagnostics as a JSON array (editors, CI)", "" });

    if (const int rc = cli.parse(args, 1, 1); rc != Cli::kContinue)
    {
        return rc;
    }

    uds::CompileOptions co;
    bool ok = true;
    co.defines = Common::defines(cli.values("define"), &ok);
    co.payloadDir = cli.value("payload");

    if (!ok)
    {
        return Cli::kUsage;
    }

    const auto lintFile = uds::lintFile(cli.arg(0), co);

    if (cli.isSet("json"))
    {
        std::cout << diagnosticsJson(lintFile).dump() << "\n";
        return uds::hasErrors(lintFile) ? kFail : Cli::kOk;
    }

    Common::print(lintFile);

    if (uds::hasErrors(lintFile))
    {
        return kFail;
    }

    std::cout << "ok: no errors for windows, macos and linux\n";
    return Cli::kOk;
}

int ScriptCommands::grammar(const std::vector<std::string>& args)
{
    Cli cli("grammar");

    cli.add({ "vscode", "", "TextMate grammar for the VS Code extension", "" })
        .add(Common::output("Output file (default: stdout)"));

    if (const int rc = cli.parse(args, 0, 0); rc != Cli::kContinue)
    {
        return rc;
    }

    const std::string vscode = Grammar::vscode();

    if (!cli.isSet("output"))
    {
        std::cout << vscode;
        return Cli::kOk;
    }

    return Common::write(cli.value("output"), vscode) ? Cli::kOk : kFail;
}

std::optional<std::string> ScriptCommands::uninstallScript(const Cli& cli, const uds::CompileOptions& options)
{
    if (!cli.isSet("uninstall"))
    {
        return std::string();
    }

    const auto compiled = uds::compileFile(cli.value("uninstall"), options);

    Common::print(compiled.diagnostics);

    if (!compiled.ok())
    {
        return std::nullopt;
    }

    return compiled.program->dump();
}

int ScriptCommands::readBuildOptions(const Cli& cli, const std::string& platform, pkg::BuildOptions* options)
{
    std::int64_t level = 0; // not a number: 0, as before
    if (cli.isSet("level"))
    {
        options->compressionLevel = base::Text::toInt64(cli.value("level"), &level) ? int(level) : 0;
    }

    const bool old = uds::Program::forOldSystem(platform);
    const std::string how = cli.isSet("compression") ? cli.value("compression") : old ? "gzip" : "zstd";

    if (how != "gzip" && how != "zstd")
    {
        std::cerr << "error: --compression is zstd or gzip\n";
        return Cli::kUsage;
    }

    if (how == "zstd" && old)
    {
        std::cerr << "error: the client for " << platform << " opens gzip packages only\n";
        return Cli::kUsage;
    }

    options->compression = how == "gzip" ? pkg::BuildOptions::Compression::Gzip : pkg::BuildOptions::Compression::Zstd;
    return Cli::kOk;
}

int ScriptCommands::package(const std::vector<std::string>& args)
{
    Cli cli("package");

    Common::script(cli)
        .add(Common::output("Output .upkg"))
        .add({ "uninstall", "script", "Separate uninstall script", "" })
        .add({ "level", "n", "Compression level (default 9)", "" })
        .add(
        {
            "compression", "how", "zstd, or gzip, which the clients for old systems need (default: by platform)", ""
        });

    if (const int rc = cli.parse(args, 1, 1); rc != Cli::kContinue)
    {
        return rc;
    }

    if (!cli.isSet("output") || !cli.isSet("payload"))
    {
        std::cerr << "error: package needs -o and --payload\n";
        return Cli::kUsage;
    }

    uds::CompileOptions compileOptions;

    if (!Common::compileOptions(cli, &compileOptions))
    {
        return Cli::kUsage;
    }

    const auto compiled = uds::compileFile(cli.arg(0), compileOptions);

    Common::print(compiled.diagnostics);

    if (!compiled.ok())
    {
        return kFail;
    }

    if (compiled.program->product.empty() || compiled.program->version.empty())
    {
        std::cerr << "error: the script must declare Product and Version\n";
        return kFail;
    }

    const auto uninstall = uninstallScript(cli, compileOptions);

    if (!uninstall)
    {
        return kFail;
    }

    pkg::PackageInfo info{ 1, compiled.program->product, compiled.program->version, compileOptions.target.id() };
    pkg::BuildOptions options;

    if (const int code = readBuildOptions(cli, info.platform, &options); code != Cli::kOk)
    {
        return code;
    }

    const std::string out = cli.value("output");

    const auto built =
        pkg::Package::build(out, info, compiled.program->dump(), *uninstall, compileOptions.payloadDir, options);
    if (!built)
    {
        std::cerr << "error: " << built.error().message << "\n";
        return kFail;
    }

    std::error_code ec;
    const auto size = std::filesystem::file_size(base::Fs::path(out), ec);

    std::cout << "wrote " << out << " (" << info.product << " " << info.version << ", " << info.platform << ", "
              << (ec ? 0 : size) << " bytes)\n";
    return Cli::kOk;
}

int ScriptCommands::inspect(const std::vector<std::string>& args)
{
    Cli cli("inspect");

    if (const int rc = cli.parse(args, 1, 1); rc != Cli::kContinue)
    {
        return rc;
    }

    return cli.arg(0).ends_with(".upkg") ? inspectPackage(cli.arg(0)) : inspectScript(cli.arg(0));
}

void ScriptCommands::addRunOptions(Cli* cli)
{
    Common::script(*cli)
        .add({ "instdir", "dir", "Install directory (overrides InstallDir)", "" })
        .add({ "sandbox", "dir", "Redirect $HOME, $TEMP, env snippets... below this directory", "" })
        .add({ "mode", "mode", "install | upgrade | downgrade | repair", "install" })
        .add({ "prev", "version", "Previously installed version ($PREV_VERSION)", "" })
        .add({ "sections", "list", "Comma-separated section ids/names to install", "" })
        .add({ "dry-run", "", "Print what would happen, change nothing", "" })
        .add({ "save-log", "file", "Write the install log (JSON) for `uninstall`", "" })
        .add(
        {
            "set",
            "name=value",
            "Give a declared variable a value (custom page fields, the license key)",
            "",
            {},
            true
        })
        .add({ "trace", "", "Print every instruction, its result and the variables it changed", "" })
        .add({ "trace-json", "file", "Write the same trace as JSON lines to FILE", "" })
        .add({ "break-on-fail", "", "At a failing instruction, print all variables before the rollback", "" });
}

int ScriptCommands::run(const std::vector<std::string>& args)
{
    Cli cli("run");

    addRunOptions(&cli);

    if (const int rc = cli.parse(args, 1, 1); rc != Cli::kContinue)
    {
        return rc;
    }

    Loaded loaded;

    if (!loaded.load(cli, cli.arg(0), false))
    {
        return kFail;
    }

    uds::RunOptions ro = runOptions(cli);

    if (cli.isSet("payload"))
    {
        loaded.payloadDir = cli.value("payload");
    }

    ro.payloadDir = loaded.payloadDir;
    ro.mode = cli.value("mode");
    ro.prevVersion = cli.value("prev");
    ro.dryRun = cli.isSet("dry-run");

    if (cli.isSet("sections"))
    {
        ro.selectionGiven = true;
        ro.selectedSections = nonEmpty(base::Text::split(cli.value("sections"), ','));
    }

    TraceHost host;

    if (const int rc = traceOptions(cli, *loaded.program, &ro, &host); rc != Cli::kContinue)
    {
        return rc;
    }

    const auto result = uds::Interpreter::run(*loaded.program, ro);

    if (result.ok)
    {
        host.bar.finish();
    }

    report(result);

    if (result.ok && cli.isSet("save-log") &&
        !Common::write(cli.value("save-log"), InstallLogEntry::toJson(result.installLog).dumpPretty()))
    {
        return kFail;
    }

    return result.ok ? Cli::kOk : kFail;
}

int ScriptCommands::uninstall(const std::vector<std::string>& args)
{
    Cli cli("uninstall");

    Common::script(cli)
        .add({ "log", "file", "Install log written by `run --save-log`", "" })
        .add({ "instdir", "dir", "Install directory", "" })
        .add({ "sandbox", "dir", "Redirect system locations below this directory", "" });

    if (const int rc = cli.parse(args, 1, 1); rc != Cli::kContinue)
    {
        return rc;
    }

    if (!cli.isSet("log"))
    {
        std::cerr << "error: uninstall needs --log\n";
        return Cli::kUsage;
    }

    const auto text = base::Fs::readFile(cli.value("log"), kMaxInput);

    if (!text)
    {
        std::cerr << "error: cannot read " << cli.value("log") << "\n";
        return kFail;
    }

    std::string why;
    const auto json = base::Json::parse(*text, &why);

    if (!json || !json->isArray())
    {
        std::cerr << "error: " << cli.value("log") << " is not an install log" << (why.empty() ? "" : ": " + why)
                  << "\n";
        return kFail;
    }

    Loaded loaded;

    if (!loaded.load(cli, cli.arg(0), true))
    {
        return kFail;
    }

    uds::RunOptions ro = runOptions(cli);
    ConsoleHost host;
    ro.host = &host;
    const auto result = uds::Interpreter::uninstall(*loaded.program, InstallLogEntry::fromJsonArray(*json), ro);

    if (result.ok)
    {
        host.bar.finish();
    }

    report(result);
    return result.ok ? Cli::kOk : kFail;
}

base::Json ScriptCommands::diagnosticsJson(const std::vector<uds::Diagnostic>& d)
{
    base::Json array = base::Json::Array{};

    for (const auto& x : d)
    {
        base::Json from = base::Json::Array{};

        for (const std::string& f : x.includedFrom)
        {
            from.push(f);
        }

        array.push(base::Json()
                       .set("file", x.file)
                       .set("line", x.line)
                       .set("col", x.col)
                       .set("severity", x.severity == uds::Diagnostic::Severity::Error ? "error" : "warning")
                       .set("message", x.message)
                       .set("includedFrom", from));
    }

    return array;
}

int ScriptCommands::inspectPackage(const std::string& path)
{
    const auto inspected = pkg::Package::inspect(path);

    if (!inspected)
    {
        std::cerr << "error: " << inspected.error().message << "\n";
        return kFail;
    }

    std::cout << "package  " << inspected->info.product << " " << inspected->info.version << " ("
              << inspected->info.platform << "), format " << inspected->info.formatVersion << "\n"
              << "uninstall script: " << (inspected->hasUninstallScript ? "yes" : "no") << "\n"
              << "payload: " << inspected->entries.size() << " entries, " << inspected->payloadBytes << " bytes\n";

    for (const auto& e : inspected->entries)
    {
        char cols[48];

        std::snprintf(cols, sizeof cols, "%04o %10lld", unsigned(e.mode), static_cast<long long>(e.size));
        std::cout << (e.isDir ? "  d " : "  - ") << cols << "  " << e.path << "\n";
    }

    return Cli::kOk;
}

int ScriptCommands::inspectScript(const std::string& path)
{
    const auto text = base::Fs::readFile(path, kMaxInput);

    if (!text)
    {
        std::cerr << "error: cannot read " << path << "\n";
        return kFail;
    }

    std::string otherText;
    const auto program = uds::Program::parse(*text, &otherText);

    if (!program)
    {
        std::cerr << "error: not a valid compiled script: " << otherText << "\n";
        return kFail;
    }

    std::cout << "script   " << program->product << " " << program->version << " (" << program->target << ")\n"
              << "sections " << program->sections.size() << ", functions " << program->functions.size()
              << ", instructions " << program->instructionCount() << "\n";

    for (const auto& s : program->sections)
    {
        std::cout << "  section " << s.name
                  << (s.required   ? " [required]"
                      : s.optional ? " [optional]"
                                   : "")
                  << ": " << s.code.size() << " instructions\n";
    }

    return Cli::kOk;
}

uds::RunOptions ScriptCommands::runOptions(const Cli& c)
{
    uds::RunOptions options;

    if (c.isSet("sandbox"))
    {
        options.system = uds::SystemContext::sandbox(base::Fs::absolutePath(c.value("sandbox")));
    }

    options.instDir = c.value("instdir");
    return options;
}

int ScriptCommands::traceOptions(const Cli& c, const uds::Program& program, uds::RunOptions* ro, TraceHost* host)
{
    host->lines = c.isSet("trace");
    host->breakOnFail = c.isSet("break-on-fail");

    if (c.isSet("trace-json"))
    {
        host->json =
            std::make_unique<std::ofstream>(base::Fs::path(c.value("trace-json")), std::ios::binary | std::ios::trunc);

        if (!*host->json)
        {
            std::cerr << "error: cannot write " << c.value("trace-json") << "\n";
            return kFail;
        }
    }

    if (!program.activation.keyVar.empty())
    {
        host->secretVars.push_back(program.activation.keyVar);
    }

    for (const std::string& s : c.values("set"))
    {
        const std::size_t eq = s.find('=');

        if (eq == 0 || eq == std::string::npos)
        {
            std::cerr << "error: --set needs NAME=VALUE\n";
            return Cli::kUsage;
        }

        const std::string name = base::Text::upperUnicode(s.substr(0, eq));
        const std::string value = s.substr(eq + 1);

        ro->presetVars[name] = base::Text::replaceAll(value, "$", "$$"); // data, not script
        host->learn(name, value);
    }

    host->on = host->lines || host->breakOnFail || host->json; // off: no per-op cost
    ro->host = host;
    return Cli::kContinue;
}

void ScriptCommands::report(const uds::RunResult& r)
{
    for (const std::string& w : r.warnings)
    {
        std::cerr << "warning: " << w << "\n";
    }

    if (r.ok)
    {
        std::cout << (r.quit ? "done (Quit)\n" : "done\n");
        return;
    }

    std::cerr << "error: " << r.error;

    if (r.errorLine)
    {
        std::cerr << " (" << r.errorFile << ":" << r.errorLine << ")";
    }

    std::cerr << "\n";

    if (r.rolledBack)
    {
        std::cerr << "rolled back " << r.rollback.entriesUndone << " operation(s)\n";
    }

    for (const std::string& w : r.rollback.warnings)
    {
        std::cerr << "rollback warning: " << w << "\n";
    }

    for (const std::string& i : r.rollback.irreversible)
    {
        std::cerr << "not undone (external command): " << i << "\n";
    }
}
