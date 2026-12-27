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
    Cli c("compile");
    Common::script(c).add(Common::output("Output file (default: stdout)"));

    if (const int rc = c.parse(args, 1, 1); rc != Cli::kContinue)
    {
        return rc;
    }

    uds::CompileOptions co;

    if (!Common::compileOptions(c, &co))
    {
        return Cli::kUsage;
    }

    const auto r = uds::compileFile(c.arg(0), co);
    Common::print(r.diagnostics);

    if (!r.ok())
    {
        return kFail;
    }

    const std::string json = r.program->toJson().dumpPretty();

    if (!c.isSet("output"))
    {
        std::cout << json;
        return Cli::kOk;
    }

    return Common::write(c.value("output"), json) ? Cli::kOk : kFail;
}

int ScriptCommands::lint(const std::vector<std::string>& args)
{
    Cli c("lint");
    c.add(Common::define())
        .add(Common::payload())
        .add({ "json", "", "Print the diagnostics as a JSON array (editors, CI)", "" });

    if (const int rc = c.parse(args, 1, 1); rc != Cli::kContinue)
    {
        return rc;
    }

    uds::CompileOptions co;
    bool ok = true;
    co.defines = Common::defines(c.values("define"), &ok);
    co.payloadDir = c.value("payload");

    if (!ok)
    {
        return Cli::kUsage;
    }

    const auto d = uds::lintFile(c.arg(0), co);

    if (c.isSet("json"))
    {
        std::cout << diagnosticsJson(d).dump() << "\n";
        return uds::hasErrors(d) ? kFail : Cli::kOk;
    }

    Common::print(d);

    if (uds::hasErrors(d))
    {
        return kFail;
    }

    std::cout << "ok: no errors for windows, macos and linux\n";
    return Cli::kOk;
}

int ScriptCommands::grammar(const std::vector<std::string>& args)
{
    Cli c("grammar");
    c.add({ "vscode", "", "TextMate grammar for the VS Code extension", "" })
        .add(Common::output("Output file (default: stdout)"));

    if (const int rc = c.parse(args, 0, 0); rc != Cli::kContinue)
    {
        return rc;
    }

    const std::string g = Grammar::vscode();

    if (!c.isSet("output"))
    {
        std::cout << g;
        return Cli::kOk;
    }

    return Common::write(c.value("output"), g) ? Cli::kOk : kFail;
}

int ScriptCommands::package(const std::vector<std::string>& args)
{
    Cli c("package");
    Common::script(c)
        .add(Common::output("Output .upkg"))
        .add({ "uninstall", "script", "Separate uninstall script", "" })
        .add({ "level", "n", "Compression level (default 9)", "" })
        .add(
        {
            "compression", "how", "zstd, or gzip, which the clients for old systems need (default: by platform)", ""
        });

    if (const int rc = c.parse(args, 1, 1); rc != Cli::kContinue)
    {
        return rc;
    }

    if (!c.isSet("output") || !c.isSet("payload"))
    {
        std::cerr << "error: package needs -o and --payload\n";
        return Cli::kUsage;
    }

    uds::CompileOptions co;

    if (!Common::compileOptions(c, &co))
    {
        return Cli::kUsage;
    }

    const auto r = uds::compileFile(c.arg(0), co);
    Common::print(r.diagnostics);

    if (!r.ok())
    {
        return kFail;
    }

    if (r.program->product.empty() || r.program->version.empty())
    {
        std::cerr << "error: the script must declare Product and Version\n";
        return kFail;
    }

    std::string uninstall;

    if (c.isSet("uninstall"))
    {
        const auto u = uds::compileFile(c.value("uninstall"), co);
        Common::print(u.diagnostics);

        if (!u.ok())
        {
            return kFail;
        }

        uninstall = u.program->dump();
    }

    pkg::PackageInfo info{ 1, r.program->product, r.program->version, co.target.id() };
    pkg::BuildOptions bo;

    std::int64_t level = 0; // not a number: 0, as before
    if (c.isSet("level"))
    {
        bo.compressionLevel = base::Text::toInt64(c.value("level"), &level) ? int(level) : 0;
    }

    const bool old = uds::Program::forOldSystem(info.platform);
    const std::string how = c.isSet("compression") ? c.value("compression") : old ? "gzip" : "zstd";

    if (how != "gzip" && how != "zstd")
    {
        std::cerr << "error: --compression is zstd or gzip\n";
        return Cli::kUsage;
    }

    if (how == "zstd" && old)
    {
        std::cerr << "error: the client for " << info.platform << " opens gzip packages only\n";
        return Cli::kUsage;
    }

    bo.compression = how == "gzip" ? pkg::BuildOptions::Compression::Gzip : pkg::BuildOptions::Compression::Zstd;
    const std::string out = c.value("output");

    const auto b = pkg::Package::build(out, info, r.program->dump(), uninstall, co.payloadDir, bo);
    if (!b)
    {
        std::cerr << "error: " << b.error().message << "\n";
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
    Cli c("inspect");

    if (const int rc = c.parse(args, 1, 1); rc != Cli::kContinue)
    {
        return rc;
    }

    return c.arg(0).ends_with(".upkg") ? inspectPackage(c.arg(0)) : inspectScript(c.arg(0));
}

int ScriptCommands::run(const std::vector<std::string>& args)
{
    Cli c("run");
    Common::script(c)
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

    if (const int rc = c.parse(args, 1, 1); rc != Cli::kContinue)
    {
        return rc;
    }

    Loaded l;

    if (!l.load(c, c.arg(0), false))
    {
        return kFail;
    }

    uds::RunOptions ro = runOptions(c);

    if (c.isSet("payload"))
    {
        l.payloadDir = c.value("payload");
    }

    ro.payloadDir = l.payloadDir;
    ro.mode = c.value("mode");
    ro.prevVersion = c.value("prev");
    ro.dryRun = c.isSet("dry-run");

    if (c.isSet("sections"))
    {
        ro.selectionGiven = true;
        ro.selectedSections = nonEmpty(base::Text::split(c.value("sections"), ','));
    }

    TraceHost host;

    if (const int rc = traceOptions(c, *l.program, &ro, &host); rc != Cli::kContinue)
    {
        return rc;
    }

    const auto r = uds::Interpreter::run(*l.program, ro);

    if (r.ok)
    {
        host.bar.finish();
    }

    report(r);

    if (r.ok && c.isSet("save-log") &&
        !Common::write(c.value("save-log"), InstallLogEntry::toJson(r.installLog).dumpPretty()))
    {
        return kFail;
    }

    return r.ok ? Cli::kOk : kFail;
}

int ScriptCommands::uninstall(const std::vector<std::string>& args)
{
    Cli c("uninstall");
    Common::script(c)
        .add({ "log", "file", "Install log written by `run --save-log`", "" })
        .add({ "instdir", "dir", "Install directory", "" })
        .add({ "sandbox", "dir", "Redirect system locations below this directory", "" });

    if (const int rc = c.parse(args, 1, 1); rc != Cli::kContinue)
    {
        return rc;
    }

    if (!c.isSet("log"))
    {
        std::cerr << "error: uninstall needs --log\n";
        return Cli::kUsage;
    }

    const auto text = base::Fs::readFile(c.value("log"), kMaxInput);

    if (!text)
    {
        std::cerr << "error: cannot read " << c.value("log") << "\n";
        return kFail;
    }

    std::string why;
    const auto json = base::Json::parse(*text, &why);

    if (!json || !json->isArray())
    {
        std::cerr << "error: " << c.value("log") << " is not an install log" << (why.empty() ? "" : ": " + why) << "\n";
        return kFail;
    }

    Loaded l;

    if (!l.load(c, c.arg(0), true))
    {
        return kFail;
    }

    uds::RunOptions ro = runOptions(c);
    ConsoleHost host;
    ro.host = &host;
    const auto r = uds::Interpreter::uninstall(*l.program, InstallLogEntry::fromJsonArray(*json), ro);

    if (r.ok)
    {
        host.bar.finish();
    }

    report(r);
    return r.ok ? Cli::kOk : kFail;
}

base::Json ScriptCommands::diagnosticsJson(const std::vector<uds::Diagnostic>& d)
{
    base::Json a = base::Json::Array{};

    for (const auto& x : d)
    {
        base::Json from = base::Json::Array{};

        for (const std::string& f : x.includedFrom)
        {
            from.push(f);
        }

        a.push(base::Json()
                   .set("file", x.file)
                   .set("line", x.line)
                   .set("col", x.col)
                   .set("severity", x.severity == uds::Diagnostic::Severity::Error ? "error" : "warning")
                   .set("message", x.message)
                   .set("includedFrom", from));
    }

    return a;
}

int ScriptCommands::inspectPackage(const std::string& path)
{
    const auto l = pkg::Package::inspect(path);

    if (!l)
    {
        std::cerr << "error: " << l.error().message << "\n";
        return kFail;
    }

    std::cout << "package  " << l->info.product << " " << l->info.version << " (" << l->info.platform << "), format "
              << l->info.formatVersion << "\n"
              << "uninstall script: " << (l->hasUninstallScript ? "yes" : "no") << "\n"
              << "payload: " << l->entries.size() << " entries, " << l->payloadBytes << " bytes\n";

    for (const auto& e : l->entries)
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

    std::string e;
    const auto p = uds::Program::parse(*text, &e);

    if (!p)
    {
        std::cerr << "error: not a valid compiled script: " << e << "\n";
        return kFail;
    }

    std::cout << "script   " << p->product << " " << p->version << " (" << p->target << ")\n"
              << "sections " << p->sections.size() << ", functions " << p->functions.size() << ", instructions "
              << p->instructionCount() << "\n";

    for (const auto& s : p->sections)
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
    uds::RunOptions o;

    if (c.isSet("sandbox"))
    {
        o.system = uds::SystemContext::sandbox(base::Fs::absolutePath(c.value("sandbox")));
    }

    o.instDir = c.value("instdir");
    return o;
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
