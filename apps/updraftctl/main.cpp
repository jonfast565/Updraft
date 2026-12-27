// updraftctl — publisher/developer CLI for the Updraft installer scripts (UDS).
//   compile | lint | package | inspect | run | uninstall
#include "AgentCommand.h"
#include "TokenFile.h"
#include "CatalogCommand.h"
#include "CertCommand.h"
#include "External.h"
#include "Fleet.h"
#include "KeyCommand.h"
#include "NativePackaging.h"
#include "Publish.h"
#include "SfxCommand.h"
#ifdef UPDRAFT_MAC_PACKAGING
#include "MacPackaging.h"
#endif
#include "updraft/base/BuildVersion.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/Progress.h"
#include "updraft/base/Text.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/package/Package.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/OpTable.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>

using namespace updraft;
using base::CommandLine;
using base::Fs;
using base::Json;
using base::Text;

namespace
{

constexpr int kOk = 0, kFail = 1, kUsage = 2;
constexpr std::size_t kMaxInput = std::size_t(256) << 20;

void usage()
{
    std::cerr
        << "updraftctl <command> [options]\n\n"
           "  compile   SCRIPT [-p PLATFORM] [--payload DIR] [-D NAME=VALUE]... [-o FILE]   compile to IR (.udsc JSON)\n"
           "  grammar   --vscode [-o FILE]   TextMate grammar for tools/vscode-uds (generated from the op table)\n"
           "  lint      SCRIPT [-D NAME=VALUE]...                                            check for all three platforms\n"
           "  package   SCRIPT -o OUT.upkg --payload DIR [-p PLATFORM] [--uninstall SCRIPT] [-D ...] [--level N]\n"
           "  cert      root NAME | request ID | issue ID.csr --may ... | renew | revoke | show FILE    certificates, accounts and the trust file\n"
           "  key       import FILE | show | remove FINGERPRINT | backup FILE | restore FILE | github   your approval key on this computer; then no --key is needed\n"
           "  delta     OLD.upkg NEW.upkg -o X.udelta                                                  binary delta between two packages (attach with release --delta)\n"
           "  external  add FILE|--url URL --platform ID -o SPEC.json                                    describe a vendor installer (Qt, an MSI...) to publish with release --external\n"
           "  release   create (--repo O/R | --to dir:PATH) --key K PKG...                               approve a manifest and publish a release (GitHub, or a folder for any static host)\n"
           "  policy    show|promote|rollout|recall|step-back|unrecall|pin|unpin|override|expire|renew ...       edit + approve channels.json\n"
           "  catalog   show|grant|withdraw|set|remove|category|collection ...                           the software people can choose (catalog.json)\n"
           "  verify    FILE [--root root.pem] [--trust trust.json]                                    check an approved manifest, policy, catalogue or trust file\n"
           "  agent     status|products|check|pause|resume|history [N]|jobs [N]|install P V|rollback P [V]|cancel J\n"
           "            control a running updraftd; --wait follows install/rollback with a progress bar\n"
           "            approve P [V] [--tonight] | skip P [V]: a release waiting for approval (install_mode ask)\n"
           "  fleet     status --server URL --token-file FILE [--product P] [--channel C] [--json]            machines per version, failures, rollbacks (updraftfleetd)\n"
           "            machines|compliance --server URL --token-file FILE [--json]                           inventory / rule results (compliance --fail-on-noncompliant for CI)\n"
           "            push --server URL --token-file FILE --key FILE --action install|rollback|check-now|pause|resume ...   approve a command and send it through the server\n"
           "  approve-package FILE.upkg --key K [-o FILE.sig]                                          approve a package for installers run by hand (with --root and --trust, or after fleet trust)\n"
           "  sfx       FILE.upkg -o INSTALLER [--stub updraft-setup] [--signature FILE.sig]                                 single-file installer (stub + package; default stub: updraft-setup-static, else updraft-setup)\n"
           "  deb       FILE.upkg -o Name.deb --stub updraft-setup [--arch amd64|arm64] [--set N=V]... [--sections a,b] [--agent-config F]   Debian package that runs the setup silently\n"
           "  rpm       FILE.upkg -o Name.rpm --stub updraft-setup [--arch x86_64|aarch64] [--set N=V]... [--sections a,b] [--agent-config F]   RPM package, same layout\n"
#ifdef UPDRAFT_MAC_PACKAGING
           "  macapp    FILE.upkg -o Name.app [--bundle-id ID] [--stub F] [--deploy-tool macdeployqt] [--sign-cmd CMD]   signable macOS setup app (package as a resource)\n"
           "  dmg       Name.app -o Name.dmg [--volname V] [--sign-cmd CMD]                             disk image: the app + an Applications link\n"
           "  pkg       Name.app -o Name.pkg [--identifier ID] [--set N=V]... [--sections a,b] [--sign IDENTITY]   Installer package that runs the app silently\n"
#endif
           "  inspect   FILE.upkg | FILE.udsc                                                show package or IR contents\n"
           "  run       SCRIPT|FILE.upkg [--payload DIR] [--instdir DIR] [--sandbox DIR] [--mode MODE] [--prev VERSION]\n"
           "            [--sections a,b] [--dry-run] [--save-log FILE] [-D ...]            headless run (developer runner)\n"
           "            [--set NAME=VALUE]... [--trace] [--trace-json FILE] [--break-on-fail]   (debugging)\n"
           "  uninstall SCRIPT|FILE.upkg --log FILE [--instdir DIR] [--sandbox DIR]         undo a run using its install log\n\n"
           "PLATFORM is e.g. linux-x64, macos-arm64, windows-x64 (default: this machine). Exit code 0 = success, 1 = failure, 2 = usage.\n";
}

// One subcommand's options. run() parses; a result other than kContinue is the exit code (an error, or --help shown).
class Cli
{
public:
    static constexpr int kContinue = -1;

    explicit Cli(const std::string& command)
        : m_p("updraftctl " + command, "")
    {}

    Cli& add(CommandLine::Option o)
    {
        m_p.add(std::move(o));
        return *this;
    }

    int parse(const std::vector<std::string>& args, std::size_t minPos, std::size_t maxPos)
    {
        m_p.positionals(0, 1024, "ARG...");

        std::string why;
        if (!m_p.parse(args, &why))
        {
            std::cerr << "error: " << why << "\n";
            return kUsage;
        }

        if (m_p.helpRequested())
        {
            std::cout << m_p.helpText();
            return kOk;
        }

        const std::size_t n = m_p.positional().size();
        if (n >= minPos && n <= maxPos)
        {
            return kContinue;
        }

        std::cerr << "error: expected "
                  << (minPos == maxPos ? std::to_string(minPos)
                                       : std::to_string(minPos) + ".." + std::to_string(maxPos))
                  << " argument(s)\n";
        return kUsage;
    }

    bool isSet(std::string_view n) const { return m_p.isSet(n); }

    std::string value(std::string_view n) const { return m_p.value(n); }

    std::vector<std::string> values(std::string_view n) const { return m_p.values(n); }

    const std::string& arg(std::size_t i) const { return m_p.positional()[i]; }

private:
    CommandLine m_p;
};

// Options several commands share, and what they become.
class Common
{
public:
    static CommandLine::Option platform()
    {
        return { "platform", "os-arch", "Target platform (default: this machine)", "", { "p" } };
    }

    static CommandLine::Option payload()
    {
        return { "payload", "dir", "Payload directory (File globs resolve here)", "" };
    }

    static CommandLine::Option define()
    {
        return { "define", "name=value", "Define NAME[=VALUE] for the preprocessor", "", { "D" }, true };
    }

    static CommandLine::Option output(const std::string& help) { return { "output", "file", help, "", { "o" } }; }

    static Cli& script(Cli& c) { return c.add(platform()).add(payload()).add(define()); }

    static std::map<std::string, std::string> defines(const std::vector<std::string>& list, bool* ok)
    {
        std::map<std::string, std::string> m;

        *ok = true;
        for (const std::string& d : list)
        {
            const std::size_t eq = d.find('=');

            if (d.empty() || eq == 0)
            {
                std::cerr << "error: bad -D '" << d << "' (use NAME=VALUE)\n";
                *ok = false;
                continue;
            }

            m[d.substr(0, eq)] = eq == std::string::npos ? std::string("1") : d.substr(eq + 1);
        }

        return m;
    }

    static bool compileOptions(const Cli& c, uds::CompileOptions* o)
    {
        const std::string id = c.isSet("platform") ? c.value("platform") : base::Platform::currentPlatformId();
        const auto t = uds::Target::parse(id);

        if (!t)
        {
            std::cerr << "error: unknown platform '" << c.value("platform") << "' (expected os-arch, e.g. linux-x64)\n";
            return false;
        }

        o->target = *t;
        o->payloadDir = c.value("payload");
        bool ok = true;
        o->defines = defines(c.values("define"), &ok);
        return ok;
    }

    static void print(const std::vector<uds::Diagnostic>& d)
    {
        for (const auto& x : d)
        {
            std::cerr << x.toString() << "\n";
        }
    }

    static bool write(const std::string& path, std::string_view data)
    {
        std::ofstream f(Fs::path(path), std::ios::binary | std::ios::trunc);
        if (f.write(data.data(), std::streamsize(data.size())) && f.flush())
        {
            return true;
        }

        std::cerr << "error: cannot write " << path << "\n";
        return false;
    }
};

// The VS Code grammar for .uds, generated from the op table so it never falls behind the language.
class Grammar
{
public:
    static std::string vscode()
    {
        std::vector<std::string> ops;

        for (const uds::OpSpec& s : uds::OpTable::all())
        {
            ops.push_back(escape(s.name));
        }

        std::sort(ops.begin(), ops.end());
        std::vector<std::string> kw = uds::OpTable::controlKeywords();
        kw.insert(kw.end(), { "field", "pageend", "langstring" });
        std::sort(kw.begin(), kw.end());
        Json g;
        g.set("$schema", "https://raw.githubusercontent.com/martinring/tmlanguage/master/tmlanguage.json")
            .set("name", "UDS")
            .set("scopeName", "source.uds")
            .set("fileTypes", Json::Array{ "uds" })
            .set("comment", "Generated by `updraftctl grammar --vscode`; do not edit.")
            .set("patterns", patterns(Text::join(kw, "|"), Text::join(ops, "|")))
            .set("repository", repository());
        return g.dumpPretty();
    }

private:
    // A regular expression matching `s` literally: every character but letters, digits and '_' gets a backslash.
    static std::string escape(std::string_view s)
    {
        std::string out;

        for (const unsigned char c : s)
        {
            if (c == 0)
            {
                out += "\\0";
                continue;
            }

            const bool plain = std::isalnum(c) || c == '_' || (c & 0xC0) == 0x80;
            if (!plain)
            {
                out += '\\';
            }

            out += char(c);
        }

        return out;
    }

    static Json rule(const std::string& name, const std::string& match)
    {
        return Json().set("name", name).set("match", match);
    }

    static Json include(const std::string& what) { return Json().set("include", what); }

    static Json quoted(const std::string& name, const std::string& q)
    {
        return Json()
            .set("name", name)
            .set("begin", q)
            .set("end", q)
            .set("patterns", Json::Array{ include("#inside") });
    }

    static Json patterns(const std::string& keywords, const std::string& ops)
    {
        return Json::Array
        {
            Json().set("name", "comment.block.uds").set("begin", "/\\*").set("end", "\\*/"),
            rule("comment.line.uds", "(?:^|(?<=\\s))[;#].*$"),
            rule(
                "meta.preprocessor.uds",
                "^\\s*!(?:define|undef|ifdef|ifndef|if|else|endif|include|macro|macroend|insertmacro|error|warning)\\b"),
            rule("entity.name.label.uds", "^\\s*[A-Za-z_][\\w.]*:(?=\\s|$)"),
            rule("keyword.control.flow.uds", "\\$\\{(?:If|ElseIf|Else|EndIf|While|EndWhile|ForEach|EndForEach)\\}"),
            rule("support.constant.predicate.uds", "\\$\\{[A-Za-z_]\\w*\\}"),
            quoted("string.quoted.double.uds", "\""),
            quoted("string.quoted.single.uds", "'"),
            quoted("string.quoted.other.uds", "`"),
            rule("keyword.other.directive.uds", "(?i)^\\s*(?:" + keywords + ")\\b"),
            rule("support.function.op.uds", "(?i)^\\s*(?:" + ops + ")\\b"),
            rule("variable.parameter.flag.uds", "(?<=\\s)/[A-Za-z][\\w.-]*"),
            include("#variables"),
        };
    }

    static Json repository()
    {
        const Json vars =
            Json().set("patterns", Json::Array{ rule("variable.other.uds", "\\$\\(?[A-Za-z_][A-Za-z0-9_]*\\)?") });
        const Json inside =
            Json().set("patterns", Json::Array
            {
                rule("constant.character.escape.uds", "\\$(?:\\$|\\\\[\"'`nrt])"),
                include("#variables")
            });
        return Json().set("variables", vars).set("inside", inside);
    }
};

// "SCRIPT or .upkg" resolved into a program, with the payload directory kept alive by `tmp`.
struct Loaded
{
    std::optional<uds::Program> program;
    std::string payloadDir;
    std::unique_ptr<base::ScratchDir> tmp;

    bool load(const Cli& c, const std::string& input, bool forUninstall)
    {
        if (input.ends_with(".upkg"))
        {
            return unpack(input, forUninstall);
        }

        uds::CompileOptions co;

        if (!Common::compileOptions(c, &co))
        {
            return false;
        }

        const auto r = uds::compileFile(input, co);
        Common::print(r.diagnostics);

        if (!r.ok())
        {
            return false;
        }

        program = r.program;
        payloadDir = co.payloadDir;
        return true;
    }

private:
    bool unpack(const std::string& input, bool forUninstall)
    {
        tmp = std::make_unique<base::ScratchDir>();
        const auto r = pkg::Package::extract(input, tmp->path() + "/x");

        if (!r)
        {
            std::cerr << "error: " << r.error().message << "\n";
            return false;
        }

        const std::string& ir = forUninstall && !r->uninstallScript.empty() ? r->uninstallScript : r->installScript;
        std::string e;
        program = uds::Program::parse(ir, &e);

        if (!program)
        {
            std::cerr << "error: package script is invalid: " << e << "\n";
            return false;
        }

        payloadDir = r->payloadDir;
        return true;
    }
};

// Details on stdout as before; on a terminal also a progress bar on stderr (see ConsoleProgress).
struct ConsoleHost : uds::Host
{
    base::ConsoleProgress bar;
    uds::OpProgress p;

    void detail(const std::string& line) override
    {
        std::cout.flush();

        if (bar.mode() == base::ConsoleProgress::Mode::Redraw)
        {
            bar.note(line);
        }
        else
        {
            std::cout << line << "\n" << std::flush;
        }
    }

    void progress(int i, int n, const std::string& d) override
    {
        if (std::getenv("UPDRAFTCTL_PROGRESS"))
        {
            std::cout << "[" << i + 1 << "/" << n << "] " << d << "\n"; // older scripts
        }

        p.op(i, n, d);
        show();
    }

    void stepProgress(std::int64_t done, std::int64_t total, const std::string& item) override
    {
        p.step(done, total, item);
        show();
    }

    void show()
    {
        bar.update(p.fraction(), "step " + std::to_string(p.index() + 1) + " of " + std::to_string(p.count()) + " · " +
                                     (p.item().empty() ? p.detail() : p.item()));
    }
};

// --trace: one line per instruction, with the variables it changed. Values of secret variables (the Activation key)
// are masked wherever they appear.
struct TraceHost : ConsoleHost
{
    bool lines = false, breakOnFail = false, on = false;
    std::unique_ptr<std::ofstream> json;
    std::vector<std::string> secretVars;
    std::map<std::string, std::string> secrets; // value -> mask, as they become known

    bool wantsTrace() const override { return on; }

    std::string mask(std::string s) const
    {
        for (const auto& [value, m] : secrets)
        {
            s = Text::replaceAll(s, value, m);
        }

        return s;
    }

    void learn(const std::string& var, const std::string& value)
    {
        const bool secret = std::find(secretVars.begin(), secretVars.end(), var) != secretVars.end();
        if (secret && Text::utf16Length(value) >= 4)
        {
            secrets[value] = "••••";
        }
    }

    static std::string quoted(const std::string& s) { return '"' + Text::replaceAll(s, "\"", "\\\"") + '"'; }

    static bool scratchVar(const std::string& k) // $0..$9, $R0..$R9
    {
        const std::string_view d = k.starts_with('R') ? std::string_view(k).substr(1) : std::string_view(k);
        return d.size() == 1 && d[0] >= '0' && d[0] <= '9';
    }

    void trace(const uds::TraceEvent& e) override
    {
        for (const auto& [k, v] : e.changed)
        {
            learn(k, v);
        }

        for (const auto& [k, v] : e.vars)
        {
            learn(k, v);
        }

        if (json)
        {
            writeJson(e);
        }

        if (lines)
        {
            printLine(e);
        }

        if (breakOnFail && !e.vars.empty())
        {
            printStop(e);
        }

        std::cout.flush();
    }

private:
    void writeJson(const uds::TraceEvent& e)
    {
        Json changed = Json::Array{}, args = Json::Array{};

        for (const auto& [k, v] : e.changed)
        {
            changed.push(Json().set("var", k).set("value", mask(v)));
        }

        for (const std::string& a : e.args)
        {
            args.push(mask(a));
        }

        Json o;
        o.set("file", e.file)
            .set("line", e.line)
            .set("kind", e.kind)
            .set("op", e.op)
            .set("args", args)
            .set("ok", e.ok)
            .set("journal_rows", e.journalRowsAfter - e.journalRowsBefore)
            .set("changed", changed);

        if (!e.error.empty())
        {
            o.set("error", mask(e.error));
        }

        if (e.dryRun)
        {
            o.set("dry_run", true);
        }

        *json << o.dump() << '\n';
    }

    void printLine(const uds::TraceEvent& e)
    {
        std::string l = e.file + ":" + std::to_string(e.line) + "  ";

        if (e.kind == "if")
        {
            l += std::string("If → ") + (e.ok ? "true" : "false");
        }
        else
        {
            std::vector<std::string> a;

            for (const std::string& x : e.args)
            {
                a.push_back(quoted(x));
            }

            l += e.op + (a.empty() ? std::string() : ' ' + Text::join(a, " "));
            l += e.dryRun ? std::string(" → dry run") : e.ok ? std::string(" → ok") : " → FAILED: " + e.error;

            const int rows = e.journalRowsAfter - e.journalRowsBefore;
            if (rows > 0)
            {
                l += " (journal +" + std::to_string(rows) + ")";
            }
        }

        std::cout << mask(l) << "\n";

        for (const auto& [k, v] : e.changed)
        {
            std::cout << mask("    $" + k + " = " + quoted(v)) << "\n";
        }
    }

    void printStop(const uds::TraceEvent& e)
    {
        std::cout << "--- stopped at " << e.file << ":" << e.line << " (" << e.op << " failed). Variables:\n";

        for (const auto& [k, v] : e.vars)
        {
            if (!v.empty() || !scratchVar(k))
            {
                std::cout << mask("    $" + k + " = " + quoted(v)) << "\n";
            }
        }

        std::cout << "--- " << e.journalRowsAfter << " journal row(s) written; they are rolled back now.\n";
    }
};

// compile, lint, grammar, package, inspect, run, uninstall: the script developer's commands.
class ScriptCommands
{
public:
    static int compile(const std::vector<std::string>& args)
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
            return kUsage;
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
            return kOk;
        }

        return Common::write(c.value("output"), json) ? kOk : kFail;
    }

    static int lint(const std::vector<std::string>& args)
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
            return kUsage;
        }

        const auto d = uds::lintFile(c.arg(0), co);

        if (c.isSet("json"))
        {
            std::cout << diagnosticsJson(d).dump() << "\n";
            return uds::hasErrors(d) ? kFail : kOk;
        }

        Common::print(d);

        if (uds::hasErrors(d))
        {
            return kFail;
        }

        std::cout << "ok: no errors for windows, macos and linux\n";
        return kOk;
    }

    static int grammar(const std::vector<std::string>& args)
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
            return kOk;
        }

        return Common::write(c.value("output"), g) ? kOk : kFail;
    }

    static int package(const std::vector<std::string>& args)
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
            return kUsage;
        }

        uds::CompileOptions co;

        if (!Common::compileOptions(c, &co))
        {
            return kUsage;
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
            bo.compressionLevel = Text::toInt64(c.value("level"), &level) ? int(level) : 0;
        }

        const bool old = uds::Program::forOldSystem(info.platform);
        const std::string how = c.isSet("compression") ? c.value("compression") : old ? "gzip" : "zstd";

        if (how != "gzip" && how != "zstd")
        {
            std::cerr << "error: --compression is zstd or gzip\n";
            return kUsage;
        }

        if (how == "zstd" && old)
        {
            std::cerr << "error: the client for " << info.platform << " opens gzip packages only\n";
            return kUsage;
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
        const auto size = std::filesystem::file_size(Fs::path(out), ec);
        std::cout << "wrote " << out << " (" << info.product << " " << info.version << ", " << info.platform << ", "
                  << (ec ? 0 : size) << " bytes)\n";
        return kOk;
    }

    static int inspect(const std::vector<std::string>& args)
    {
        Cli c("inspect");

        if (const int rc = c.parse(args, 1, 1); rc != Cli::kContinue)
        {
            return rc;
        }

        return c.arg(0).ends_with(".upkg") ? inspectPackage(c.arg(0)) : inspectScript(c.arg(0));
    }

    static int run(const std::vector<std::string>& args)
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
            ro.selectedSections = nonEmpty(Text::split(c.value("sections"), ','));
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

        return r.ok ? kOk : kFail;
    }

    static int uninstall(const std::vector<std::string>& args)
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
            return kUsage;
        }

        const auto text = Fs::readFile(c.value("log"), kMaxInput);

        if (!text)
        {
            std::cerr << "error: cannot read " << c.value("log") << "\n";
            return kFail;
        }

        std::string why;
        const auto json = Json::parse(*text, &why);

        if (!json || !json->isArray())
        {
            std::cerr << "error: " << c.value("log") << " is not an install log" << (why.empty() ? "" : ": " + why)
                      << "\n";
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
        return r.ok ? kOk : kFail;
    }

private:
    // [{file, line, col, severity, message, includedFrom}]; the exit code is as without --json
    static Json diagnosticsJson(const std::vector<uds::Diagnostic>& d)
    {
        Json a = Json::Array{};

        for (const auto& x : d)
        {
            Json from = Json::Array{};

            for (const std::string& f : x.includedFrom)
            {
                from.push(f);
            }

            a.push(Json()
                       .set("file", x.file)
                       .set("line", x.line)
                       .set("col", x.col)
                       .set("severity", x.severity == uds::Diagnostic::Severity::Error ? "error" : "warning")
                       .set("message", x.message)
                       .set("includedFrom", from));
        }

        return a;
    }

    static int inspectPackage(const std::string& path)
    {
        const auto l = pkg::Package::inspect(path);

        if (!l)
        {
            std::cerr << "error: " << l.error().message << "\n";
            return kFail;
        }

        std::cout << "package  " << l->info.product << " " << l->info.version << " (" << l->info.platform
                  << "), format " << l->info.formatVersion << "\n"
                  << "uninstall script: " << (l->hasUninstallScript ? "yes" : "no") << "\n"
                  << "payload: " << l->entries.size() << " entries, " << l->payloadBytes << " bytes\n";

        for (const auto& e : l->entries)
        {
            char cols[48];
            std::snprintf(cols, sizeof cols, "%04o %10lld", unsigned(e.mode), static_cast<long long>(e.size));
            std::cout << (e.isDir ? "  d " : "  - ") << cols << "  " << e.path << "\n";
        }

        return kOk;
    }

    static int inspectScript(const std::string& path)
    {
        const auto text = Fs::readFile(path, kMaxInput);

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

        return kOk;
    }

    static uds::RunOptions runOptions(const Cli& c)
    {
        uds::RunOptions o;

        if (c.isSet("sandbox"))
        {
            o.system = uds::SystemContext::sandbox(Fs::absolutePath(c.value("sandbox")));
        }

        o.instDir = c.value("instdir");
        return o;
    }

    static std::vector<std::string> nonEmpty(std::vector<std::string> v)
    {
        std::erase(v, std::string());
        return v;
    }

    // --trace, --trace-json, --break-on-fail and --set (values given here are known, and masked, before the run).
    static int traceOptions(const Cli& c, const uds::Program& program, uds::RunOptions* ro, TraceHost* host)
    {
        host->lines = c.isSet("trace");
        host->breakOnFail = c.isSet("break-on-fail");

        if (c.isSet("trace-json"))
        {
            host->json =
                std::make_unique<std::ofstream>(Fs::path(c.value("trace-json")), std::ios::binary | std::ios::trunc);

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
                return kUsage;
            }

            const std::string name = Text::upperUnicode(s.substr(0, eq)), value = s.substr(eq + 1);
            ro->presetVars[name] = Text::replaceAll(value, "$", "$$"); // data, not script
            host->learn(name, value);
        }

        host->on = host->lines || host->breakOnFail || host->json; // off: no per-op cost
        ro->host = host;
        return Cli::kContinue;
    }

    static void report(const uds::RunResult& r)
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
};

using Command = std::function<int(const std::vector<std::string>&)>;

const std::map<std::string, Command, std::less<>>& commands()
{
    static const std::map<std::string, Command, std::less<>> table =
    {
        {
            "compile",
            ScriptCommands::compile
        },
        {
            "lint",
            ScriptCommands::lint
        },
        {
            "package",
            ScriptCommands::package
        },
        {
            "inspect",
            ScriptCommands::inspect
        },
        {
            "run",
            ScriptCommands::run
        },
        {
            "grammar",
            ScriptCommands::grammar
        },
        {
            "uninstall",
            ScriptCommands::uninstall
        },
        {
            "sfx",
            SfxCommand::run
        },
        {
            "deb",
            cmdDeb
        },
        {
            "rpm",
            cmdRpm
        },
#ifdef UPDRAFT_MAC_PACKAGING
                {
                    "macapp",
                    MacPackaging::app
                },
        {
            "dmg",
            MacPackaging::dmg
        },
        {
            "pkg",
            MacPackaging::pkg
        },
#endif
                {
                    "agent",
                    AgentCommand::run
                },
        {
            "fleet",
            FleetCommand::run
        },
        {
            "external",
            ExternalCommand::run
        },
        {
            "delta",
            PublishCommands::delta
        },
        {
            "approve-package",
            PublishCommands::approvePackage
        },
        {
            "key",
            [](const std::vector<std::string>& args)
            {
                return KeyCommand::run(args);
            }
        },
        {
            "cert",
            [](const std::vector<std::string>& args)
            {
                return CertCommand::run(args);
            }
        },
        {
            "release",
            PublishCommands::release
        },
        {
            "policy",
            PublishCommands::policy
        },
        {
            "catalog",
            CatalogCommand::run
        },
        {
            "verify",
            PublishCommands::verify
        },
    };

    return table;
}

} // namespace

int main(int argc, char** argv)
{
    const std::vector<std::string> args = base::Process::arguments(argc, argv);

    if (args.empty() || args[0] == "-h" || args[0] == "--help" || args[0] == "help")
    {
        usage();
        return args.empty() ? kUsage : kOk;
    }

    keys::KeyRing::useSystem();
    keys::KnownFleet::useSystem();
    const std::string& cmd = args[0];

    if (cmd == "version" || cmd == "--version")
    {
        std::cout << base::BuildVersion::line("updraftctl") << " (UDS format " << uds::Program::kFormat << ")\n";
        return kOk;
    }

    const auto it = commands().find(cmd);

    if (it == commands().end())
    {
        std::cerr << "error: unknown command '" << cmd << "'\n";
        usage();
        return kUsage;
    }

    std::string why;
    if (!TokenFile::load(args, &why))
    {
        std::cerr << "error: " << why << "\n";
        return kUsage;
    }

    return it->second(std::vector<std::string>(args.begin() + 1, args.end()));
}
