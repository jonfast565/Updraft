// updraftctl — publisher/developer CLI for the Updraft installer scripts (UDS).
//   compile | lint | package | inspect | run | uninstall
#include "External.h"
#include "updraft/core/Result.h"
#include "updraft/core/QtText.h"
#include "Publish.h"
#include "Fleet.h"
#ifdef UPDRAFT_MAC_PACKAGING
#include "MacPackaging.h"
#include "NativePackaging.h"
#endif
#include "updraft/core/Paths.h"
#include "updraft/core/Platform.h"
#include "updraft/core/Progress.h"
#include "updraft/core/QtJson.h"
#include "updraft/ipc/Client.h"
#include "updraft/package/Package.h"
#include "updraft/package/Sfx.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"

#include <QCommandLineParser>
#include <QDateTime>
#include <QEventLoop>
#include <QTimer>
#include <QProcess>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include "updraft/uds/OpTable.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <QTemporaryDir>
#include <cstdio>

using namespace updraft;

namespace {

QTextStream &out()
{
    static QTextStream s(stdout);
    return s;
}
QTextStream &err()
{
    static QTextStream s(stderr);
    return s;
}

constexpr int kOk = 0, kFail = 1, kUsage = 2;

void usage()
{
    err() << "updraftctl <command> [options]\n\n"
             "  compile   SCRIPT [-p PLATFORM] [--payload DIR] [-D NAME=VALUE]... [-o FILE]   compile to IR (.udsc JSON)\n"
             "  grammar   --vscode [-o FILE]   TextMate grammar for tools/vscode-uds (generated from the op table)\n"
             "  lint      SCRIPT [-D NAME=VALUE]...                                            check for all three platforms\n"
             "  package   SCRIPT -o OUT.upkg --payload DIR [-p PLATFORM] [--uninstall SCRIPT] [-D ...] [--level N]\n"
             "  keygen    --out PREFIX                                                                   new Ed25519 signing keypair\n"
             "  delta     OLD.upkg NEW.upkg -o X.udelta                                                  binary delta between two packages (attach with release --delta)\n"
             "  external  add FILE|--url URL --platform ID -o SPEC.json                                    describe a vendor installer (Qt, an MSI...) to publish with release --external\n"
             "  release   create (--repo O/R | --to dir:PATH) --key K PKG...                               sign a manifest and publish a release (GitHub, or a folder for any static host)\n"
             "  policy    show|promote|rollout|recall|unrecall|pin|unpin|override ...                    edit + sign channels.json\n"
             "  verify    FILE --pubkey K                                                                check a signed manifest/policy\n"
             "  agent     status|products|check|pause|resume|history [N]|jobs [N]|install P V|rollback P [V]|cancel J\n"
             "            control a running updraftd; --wait follows install/rollback with a progress bar\n"
             "            approve P [V] [--tonight] | skip P [V]: a release waiting for approval (install_mode ask)\n"
             "  fleet     status --server URL --token T [--product P] [--channel C] [--json]            machines per version, failures, rollbacks (updraft-fleet-server)\n"
             "            machines|compliance --server URL --token T [--json]                           inventory / rule results (compliance --fail-on-noncompliant for CI)\n"
             "            push --server URL --token T --key FILE --action install|rollback|check-now|pause|resume ...   sign a command and send it through the server\n"
             "  sign-package FILE.upkg --key K [-o FILE.sig]                                             sign a package for installers run by hand\n"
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

struct Cli {
    QCommandLineParser p;
    bool parse(const QStringList &args, const QList<QCommandLineOption> &options, int minPos, int maxPos)
    {
        p.addOptions(options);
        if (!p.parse(args)) { err() << "error: " << p.errorText() << "\n"; return false; }
        const int n = int(p.positionalArguments().size());
        if (n < minPos || n > maxPos) { err() << "error: expected " << (minPos == maxPos ? QString::number(minPos) : QString("%1..%2").arg(minPos).arg(maxPos)) << " argument(s)\n"; return false; }
        return true;
    }
};

QMap<QString, QString> definesOf(const QStringList &list, bool *ok)
{
    QMap<QString, QString> m;
    *ok = true;
    for (const QString &d : list) {
        const int eq = d.indexOf(u'=');
        if (d.isEmpty() || eq == 0) { err() << "error: bad -D '" << d << "' (use NAME=VALUE)\n"; *ok = false; continue; }
        m.insert(eq < 0 ? d : d.left(eq), eq < 0 ? QStringLiteral("1") : d.mid(eq + 1));
    }
    return m;
}

bool buildOptions(Cli &c, uds::CompileOptions *o, const QString &defaultPlatform = currentPlatformId())
{
    const auto t = uds::Target::parse(c.p.isSet("platform") ? c.p.value("platform") : defaultPlatform);
    if (!t) { err() << "error: unknown platform '" << c.p.value("platform") << "' (expected os-arch, e.g. linux-x64)\n"; return false; }
    o->target = *t;
    o->payloadDir = c.p.value("payload");
    bool ok = true;
    o->defines = definesOf(c.p.values("define"), &ok);
    return ok;
}

void printDiagnostics(const QList<uds::Diagnostic> &d)
{
    for (const auto &x : d) err() << x.toString() << "\n";
}

const QList<QCommandLineOption> kCommon = {
    {{"p", "platform"}, "Target platform (default: this machine)", "os-arch"},
    {"payload", "Payload directory (File globs resolve here)", "dir"},
    {{"D", "define"}, "Define NAME[=VALUE] for the preprocessor", "name=value"},
};

int cmdCompile(const QStringList &args)
{
    Cli c;
    QList<QCommandLineOption> o = kCommon;
    o << QCommandLineOption({"o", "output"}, "Output file (default: stdout)", "file");
    if (!c.parse(args, o, 1, 1)) return kUsage;
    uds::CompileOptions co;
    if (!buildOptions(c, &co)) return kUsage;
    const auto r = uds::compileFile(c.p.positionalArguments()[0], co);
    printDiagnostics(r.diagnostics);
    if (!r.ok()) return kFail;
    const QByteArray json = QJsonDocument(r.program->toJson()).toJson(QJsonDocument::Indented);
    if (c.p.isSet("output")) {
        QFile f(c.p.value("output"));
        if (!f.open(QIODevice::WriteOnly) || f.write(json) != json.size()) { err() << "error: cannot write " << c.p.value("output") << "\n"; return kFail; }
    } else {
        out() << QString::fromUtf8(json);
    }
    return kOk;
}

int cmdLint(const QStringList &args)
{
    Cli c;
    const QCommandLineOption json("json", "Print the diagnostics as a JSON array (editors, CI)");
    if (!c.parse(args, {kCommon[2], kCommon[1], json}, 1, 1)) return kUsage;
    uds::CompileOptions co;
    bool ok = true;
    co.defines = definesOf(c.p.values("define"), &ok);
    co.payloadDir = c.p.value("payload");
    if (!ok) return kUsage;
    const auto d = uds::lintFile(c.p.positionalArguments()[0], co);
    if (c.p.isSet(json)) {
        // [{file, line, col, severity, message, includedFrom}]; exit code as without --json
        QJsonArray a;
        for (const auto &x : d)
            a.append(QJsonObject{{"file", x.file}, {"line", x.line}, {"col", x.col},
                                 {"severity", x.severity == uds::Diagnostic::Severity::Error ? "error" : "warning"},
                                 {"message", x.message}, {"includedFrom", QJsonArray::fromStringList(x.includedFrom)}});
        out() << QJsonDocument(a).toJson(QJsonDocument::Compact) << "\n";
        return uds::hasErrors(d) ? kFail : kOk;
    }
    printDiagnostics(d);
    if (uds::hasErrors(d)) return kFail;
    out() << "ok: no errors for windows, macos and linux\n";
    return kOk;
}

// The VS Code grammar for .uds, generated from the op table so it never falls behind the language.
QByteArray vscodeGrammar()
{
    QStringList ops;
    for (const uds::OpSpec &s : uds::OpTable::all()) ops << QRegularExpression::escape(QString::fromStdString(s.name));
    ops.sort();
    QStringList kw = QtText::fromStd(uds::OpTable::controlKeywords());
    kw << "field" << "pageend" << "langstring";
    kw.sort();
    auto alt = [](const QStringList &l) { return l.join(u'|'); };
    auto rule = [](const QString &name, const QString &match) { return QJsonObject{{"name", name}, {"match", match}}; };
    QJsonArray patterns{
        QJsonObject{{"name", "comment.block.uds"}, {"begin", "/\\*"}, {"end", "\\*/"}},
        rule("comment.line.uds", "(?:^|(?<=\\s))[;#].*$"),
        rule("meta.preprocessor.uds", "^\\s*!(?:define|undef|ifdef|ifndef|if|else|endif|include|macro|macroend|insertmacro|error|warning)\\b"),
        rule("entity.name.label.uds", "^\\s*[A-Za-z_][\\w.]*:(?=\\s|$)"),
        rule("keyword.control.flow.uds", "\\$\\{(?:If|ElseIf|Else|EndIf|While|EndWhile|ForEach|EndForEach)\\}"),
        rule("support.constant.predicate.uds", "\\$\\{[A-Za-z_]\\w*\\}"),
        QJsonObject{{"name", "string.quoted.double.uds"}, {"begin", "\""}, {"end", "\""}, {"patterns", QJsonArray{QJsonObject{{"include", "#inside"}}}}},
        QJsonObject{{"name", "string.quoted.single.uds"}, {"begin", "'"}, {"end", "'"}, {"patterns", QJsonArray{QJsonObject{{"include", "#inside"}}}}},
        QJsonObject{{"name", "string.quoted.other.uds"}, {"begin", "`"}, {"end", "`"}, {"patterns", QJsonArray{QJsonObject{{"include", "#inside"}}}}},
        rule("keyword.other.directive.uds", "(?i)^\\s*(?:" + alt(kw) + ")\\b"),
        rule("support.function.op.uds", "(?i)^\\s*(?:" + alt(ops) + ")\\b"),
        rule("variable.parameter.flag.uds", "(?<=\\s)/[A-Za-z][\\w.-]*"),
        QJsonObject{{"include", "#variables"}},
    };
    const QJsonObject repo{
        {"variables", QJsonObject{{"patterns", QJsonArray{rule("variable.other.uds", "\\$\\(?[A-Za-z_][A-Za-z0-9_]*\\)?")}}}},
        {"inside", QJsonObject{{"patterns", QJsonArray{rule("constant.character.escape.uds", "\\$(?:\\$|\\\\[\"'`nrt])"),
                                                         QJsonObject{{"include", "#variables"}}}}}},
    };
    const QJsonObject g{{"$schema", "https://raw.githubusercontent.com/martinring/tmlanguage/master/tmlanguage.json"},
                        {"name", "UDS"}, {"scopeName", "source.uds"}, {"fileTypes", QJsonArray{"uds"}},
                        {"comment", "Generated by `updraftctl grammar --vscode`; do not edit."},
                        {"patterns", patterns}, {"repository", repo}};
    return QJsonDocument(g).toJson(QJsonDocument::Indented);
}

int cmdGrammar(const QStringList &args)
{
    Cli c;
    const QCommandLineOption vscode("vscode", "TextMate grammar for the VS Code extension");
    const QCommandLineOption o({"o", "output"}, "Output file (default: stdout)", "file");
    if (!c.parse(args, {vscode, o}, 0, 0)) return kUsage;
    const QByteArray g = vscodeGrammar();
    if (!c.p.isSet(o)) { out() << QString::fromUtf8(g); return kOk; }
    QFile f(c.p.value(o));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(g) != g.size()) { err() << "error: cannot write " << c.p.value(o) << "\n"; return kFail; }
    return kOk;
}

int cmdPackage(const QStringList &args)
{
    Cli c;
    QList<QCommandLineOption> o = kCommon;
    o << QCommandLineOption({"o", "output"}, "Output .upkg", "file")
      << QCommandLineOption("uninstall", "Separate uninstall script", "script")
      << QCommandLineOption("level", "zstd compression level (default 9)", "n");
    if (!c.parse(args, o, 1, 1)) return kUsage;
    if (!c.p.isSet("output") || !c.p.isSet("payload")) { err() << "error: package needs -o and --payload\n"; return kUsage; }
    uds::CompileOptions co;
    if (!buildOptions(c, &co)) return kUsage;
    const auto r = uds::compileFile(c.p.positionalArguments()[0], co);
    printDiagnostics(r.diagnostics);
    if (!r.ok()) return kFail;
    if (r.program->product.isEmpty() || r.program->version.isEmpty()) {
        err() << "error: the script must declare Product and Version\n";
        return kFail;
    }
    QByteArray uninstall;
    if (c.p.isSet("uninstall")) {
        const auto u = uds::compileFile(c.p.value("uninstall"), co);
        printDiagnostics(u.diagnostics);
        if (!u.ok()) return kFail;
        uninstall = QJsonDocument(u.program->toJson()).toJson(QJsonDocument::Compact);
    }
    pkg::PackageInfo info{1, r.program->product.toStdString(), r.program->version.toStdString(), co.target.id().toStdString()};
    pkg::BuildOptions bo;
    if (c.p.isSet("level")) bo.compressionLevel = c.p.value("level").toInt();
    const auto b = pkg::Package::build((c.p.value("output")).toStdString(), info, QtBytes::view(QJsonDocument(r.program->toJson()).toJson(QJsonDocument::Compact)), QtBytes::view(uninstall), (co.payloadDir).toStdString(), bo);
    if (!b) { err() << "error: " << b.error().message << "\n"; return kFail; }
    out() << "wrote " << c.p.value("output") << " (" << info.product << " " << info.version << ", " << info.platform << ", "
          << QFileInfo(c.p.value("output")).size() << " bytes)\n";
    return kOk;
}

int cmdSfx(const QStringList &args)
{
    Cli c;
    if (!c.parse(args, {QCommandLineOption("stub", "setup executable to use as the stub (default: updraft-setup next to updraftctl)", "file"),
                         QCommandLineOption({"o", "output"}, "Output installer", "file"),
                         QCommandLineOption("signature", "package signature to embed (default: FILE.upkg.sig when it exists)", "file"),
                         QCommandLineOption("sign-cmd", "command that code-signs the installer in place; {file} is replaced by its path (run after the package is appended)", "cmd")}, 1, 1)) return kUsage;
    if (!c.p.isSet("output")) { err() << "error: sfx needs -o\n"; return kUsage; }
    QString stub = c.p.value("stub");
    if (stub.isEmpty()) {
        // Prefer the self-contained (static, silent-only) stub; fall back to the wizard stub, which needs the libraries beside it.
        const QString dir = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
        const QString ext = QStringLiteral(".exe");
#else
        const QString ext;
#endif
        stub = QFileInfo::exists(dir + "/updraft-setup-static" + ext) ? dir + "/updraft-setup-static" + ext : dir + "/updraft-setup" + ext;
    }
    const QString pkgPath = c.p.positionalArguments()[0];
    const QString sigPath = c.p.isSet("signature") ? c.p.value("signature") : pkgPath + ".sig";
    QByteArray signature;
    if (QFileInfo::exists(sigPath)) {
        QFile sf(sigPath);
        if (!sf.open(QIODevice::ReadOnly)) { err() << "error: cannot read " << sigPath << "\n"; return kFail; }
        signature = sf.readAll();
    } else if (c.p.isSet("signature")) {
        err() << "error: " << sigPath << " does not exist\n";
        return kFail;
    } else {
        err() << "note: " << pkgPath << " has no .sig; installers built with a publisher key will refuse it\n";
    }
    const auto r = pkg::Sfx::write(QString(stub).toStdString(), QString(pkgPath).toStdString(), QString(c.p.value("output")).toStdString(), QtBytes::view(signature));
    if (!r) { err() << "error: " << r.error().message << "\n"; return kFail; }
    if (c.p.isSet("sign-cmd")) {
        // Signing has to happen last (the signature must cover the appended package) and must leave the package intact.
        const QString outFile = c.p.value("output");
        const auto before = pkg::Sfx::find(QString(outFile).toStdString());
        QStringList argv = QProcess::splitCommand(c.p.value("sign-cmd"));
        bool usesFile = false;
        for (QString &a : argv) if (a.contains(QStringLiteral("{file}"))) { a.replace(QStringLiteral("{file}"), outFile); usesFile = true; }
        if (argv.isEmpty() || !usesFile) { err() << "error: --sign-cmd must name the installer with {file}\n"; return kUsage; }
        QProcess proc;
        proc.setProcessChannelMode(QProcess::MergedChannels);
        proc.start(argv.takeFirst(), argv);
        if (!proc.waitForFinished(10 * 60 * 1000) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
            err() << "error: the signing command failed:\n" << QString::fromLocal8Bit(proc.readAll()) << "\n";
            return kFail;
        }
        const auto after = pkg::Sfx::find(QString(outFile).toStdString());
        if (!before || !after || before->offset != after->offset || before->size != after->size) {
            err() << "error: the signing command damaged the installer (its embedded package can no longer be found); the file must not be used\n";
            return kFail;
        }
        const QString tmp = outFile + QStringLiteral(".check");
        QByteArray embedded, original;
        if (pkg::Sfx::copyPackage(QString(outFile).toStdString(), QString(tmp).toStdString()).ok()) {
            QFile f1(tmp), f2(c.p.positionalArguments()[0]);
            if (f1.open(QIODevice::ReadOnly) && f2.open(QIODevice::ReadOnly)) { embedded = f1.readAll(); original = f2.readAll(); }
        }
        QFile::remove(tmp);
        if (embedded.isEmpty() || embedded != original) { err() << "error: the signing command altered the embedded package; the file must not be used\n"; return kFail; }
        out() << "signed " << outFile << "\n";
    }
    out() << "wrote " << c.p.value("output") << " (" << QFileInfo(c.p.value("output")).size() << " bytes)\n";
    return kOk;
}

int cmdInspect(const QStringList &args)
{
    Cli c;
    if (!c.parse(args, {}, 1, 1)) return kUsage;
    const QString path = c.p.positionalArguments()[0];
    if (path.endsWith(".upkg")) {
        const auto l = pkg::Package::inspect((path).toStdString());
        if (!l) { err() << "error: " << l.error().message << "\n"; return kFail; }
        out() << "package  " << l->info.product << " " << l->info.version << " (" << l->info.platform << "), format " << l->info.formatVersion << "\n"
              << "uninstall script: " << (l->hasUninstallScript ? "yes" : "no") << "\n"
              << "payload: " << l->entries.size() << " entries, " << l->payloadBytes << " bytes\n";
        for (const auto &e : l->entries)
            out() << (e.isDir ? "  d " : "  - ") << QString::number(e.mode, 8).rightJustified(4, '0') << " " << QString::number(e.size).rightJustified(10) << "  " << e.path << "\n";
        return kOk;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { err() << "error: cannot read " << path << "\n"; return kFail; }
    QString e;
    const auto p = uds::Program::fromJson(QJsonDocument::fromJson(f.readAll()).object(), &e);
    if (!p) { err() << "error: not a valid compiled script: " << e << "\n"; return kFail; }
    out() << "script   " << p->product << " " << p->version << " (" << p->target << ")\n"
          << "sections " << p->sections.size() << ", functions " << p->functions.size() << ", instructions " << p->instructionCount() << "\n";
    for (const auto &s : p->sections) out() << "  section " << s.name << (s.required ? " [required]" : s.optional ? " [optional]" : "") << ": " << s.code.size() << " instructions\n";
    return kOk;
}

// Resolves "SCRIPT or .upkg" into a program (+ payload directory kept alive by `tmp`).
struct Loaded {
    std::optional<uds::Program> program;
    QString payloadDir;
    std::unique_ptr<QTemporaryDir> tmp;
};

bool load(Cli &c, const QString &input, bool forUninstall, Loaded *out_)
{
    if (input.endsWith(".upkg")) {
        out_->tmp = std::make_unique<QTemporaryDir>();
        const auto r = pkg::Package::extract((input).toStdString(), (out_->tmp->path() + "/x").toStdString());
        if (!r) { err() << "error: " << r.error().message << "\n"; return false; }
        const QByteArray ir = QtBytes::fromStd(forUninstall && !r->uninstallScript.empty() ? r->uninstallScript : r->installScript);
        QString e;
        out_->program = uds::Program::fromJson(QJsonDocument::fromJson(ir).object(), &e);
        if (!out_->program) { err() << "error: package script is invalid: " << e << "\n"; return false; }
        out_->payloadDir = QString::fromStdString(r->payloadDir);
        return true;
    }
    uds::CompileOptions co;
    if (!buildOptions(c, &co)) return false;
    const auto r = uds::compileFile(input, co);
    printDiagnostics(r.diagnostics);
    if (!r.ok()) return false;
    out_->program = r.program;
    out_->payloadDir = co.payloadDir;
    return true;
}

// Details on stdout as before; on a terminal also a progress bar on stderr (see ConsoleProgress).
struct ConsoleHost : uds::Host {
    ConsoleProgress bar;
    uds::OpProgress p;
    void detail(const QString &l) override
    {
        if (bar.mode() == ConsoleProgress::Mode::Redraw) { out().flush(); bar.note(l); }
        else { out() << l << "\n"; out().flush(); }
    }
    void progress(int i, int n, const QString &d) override
    {
        if (qEnvironmentVariableIsSet("UPDRAFTCTL_PROGRESS")) { out() << "[" << i + 1 << "/" << n << "] " << d << "\n"; }   // older scripts
        p.op(i, n, d);
        show();
    }
    void stepProgress(qint64 done, qint64 total, const QString &item) override { p.step(done, total, item); show(); }
    void show() { bar.update(p.fraction(), QStringLiteral("step %1 of %2 · %3").arg(p.index() + 1).arg(p.count()).arg(p.item().isEmpty() ? p.detail() : p.item())); }
};

void report(const uds::RunResult &r)
{
    for (const QString &w : r.warnings) err() << "warning: " << w << "\n";
    if (r.ok) { out() << (r.quit ? "done (Quit)\n" : "done\n"); return; }
    err() << "error: " << r.error;
    if (r.errorLine) err() << " (" << r.errorFile << ":" << r.errorLine << ")";
    err() << "\n";
    if (r.rolledBack) err() << "rolled back " << r.rollback.entriesUndone << " operation(s)\n";
    for (const QString &w : r.rollback.warnings) err() << "rollback warning: " << w << "\n";
    for (const QString &i : r.rollback.irreversible) err() << "not undone (external command): " << i << "\n";
}

uds::RunOptions runOptions(Cli &c)
{
    uds::RunOptions o;
    if (c.p.isSet("sandbox")) o.system = uds::SystemContext::sandbox(QDir(c.p.value("sandbox")).absolutePath());
    o.instDir = c.p.value("instdir");
    return o;
}

// --trace: one line per instruction, with the variables it changed. Values of secret variables (the Activation key)
// are masked wherever they appear.
struct TraceHost : ConsoleHost {
    bool lines = false, breakOnFail = false, on = false;
    std::unique_ptr<QFile> json;
    QStringList secretVars;
    QMap<QString, QString> secrets;   // value -> mask, as they become known
    bool wantsTrace() const override { return on; }
    QString mask(QString s) const
    {
        for (auto it = secrets.cbegin(); it != secrets.cend(); ++it) s.replace(it.key(), it.value());
        return s;
    }
    void learn(const QString &var, const QString &value)
    {
        if (secretVars.contains(var) && value.size() >= 4) secrets.insert(value, QStringLiteral("••••"));
    }
    static QString quoted(const QString &s) { return u'"' + QString(s).replace(u'"', QStringLiteral("\\\"")) + u'"'; }
    void trace(const uds::TraceEvent &e) override
    {
        for (const auto &[k, v] : e.changed) learn(k, v);
        for (auto it = e.vars.cbegin(); it != e.vars.cend(); ++it) learn(it.key(), it.value());
        if (json) {
            QJsonArray changed;
            for (const auto &[k, v] : e.changed) changed.append(QJsonObject{{"var", k}, {"value", mask(v)}});
            QJsonArray args;
            for (const QString &a : e.args) args.append(mask(a));
            QJsonObject o{{"file", e.file}, {"line", e.line}, {"kind", e.kind}, {"op", e.op}, {"args", args}, {"ok", e.ok},
                          {"journal_rows", e.journalRowsAfter - e.journalRowsBefore}, {"changed", changed}};
            if (!e.error.isEmpty()) o.insert("error", mask(e.error));
            if (e.dryRun) o.insert("dry_run", true);
            json->write(QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n');
        }
        if (lines) {
            QString l = QStringLiteral("%1:%2  ").arg(e.file).arg(e.line);
            if (e.kind == u"if") {
                l += QStringLiteral("If → %1").arg(e.ok ? "true" : "false");
            } else {
                QStringList a;
                for (const QString &x : e.args) a << quoted(x);
                l += e.op + (a.isEmpty() ? QString() : u' ' + a.join(u' '));
                l += e.dryRun ? QStringLiteral(" → dry run") : e.ok ? QStringLiteral(" → ok") : QStringLiteral(" → FAILED: %1").arg(e.error);
                const int rows = e.journalRowsAfter - e.journalRowsBefore;
                if (rows > 0) l += QStringLiteral(" (journal +%1)").arg(rows);
            }
            out() << mask(l) << "\n";
            for (const auto &[k, v] : e.changed) out() << mask(QStringLiteral("    $%1 = %2").arg(k, quoted(v))) << "\n";
        }
        if (breakOnFail && !e.vars.isEmpty()) {
            out() << QStringLiteral("--- stopped at %1:%2 (%3 failed). Variables:\n").arg(e.file).arg(e.line).arg(e.op);
            static const QRegularExpression scratch(QStringLiteral("^R?[0-9]$"));
            for (auto it = e.vars.cbegin(); it != e.vars.cend(); ++it)
                if (!it.value().isEmpty() || !scratch.match(it.key()).hasMatch())
                    out() << mask(QStringLiteral("    $%1 = %2").arg(it.key(), quoted(it.value()))) << "\n";
            out() << QStringLiteral("--- %1 journal row(s) written; they are rolled back now.\n").arg(e.journalRowsAfter);
        }
        out().flush();
    }
};

int cmdRun(const QStringList &args)
{
    Cli c;
    QList<QCommandLineOption> o = kCommon;
    o << QCommandLineOption("instdir", "Install directory (overrides InstallDir)", "dir")
      << QCommandLineOption("sandbox", "Redirect $HOME, $TEMP, env snippets... below this directory", "dir")
      << QCommandLineOption("mode", "install | upgrade | downgrade | repair", "mode", "install")
      << QCommandLineOption("prev", "Previously installed version ($PREV_VERSION)", "version")
      << QCommandLineOption("sections", "Comma-separated section ids/names to install", "list")
      << QCommandLineOption("dry-run", "Print what would happen, change nothing")
      << QCommandLineOption("save-log", "Write the install log (JSON) for `uninstall`", "file")
      << QCommandLineOption("set", "Give a declared variable a value (custom page fields, the license key)", "name=value")
      << QCommandLineOption("trace", "Print every instruction, its result and the variables it changed")
      << QCommandLineOption("trace-json", "Write the same trace as JSON lines to FILE", "file")
      << QCommandLineOption("break-on-fail", "At a failing instruction, print all variables before the rollback");
    if (!c.parse(args, o, 1, 1)) return kUsage;
    Loaded l;
    if (!load(c, c.p.positionalArguments()[0], false, &l)) return kFail;
    uds::RunOptions ro = runOptions(c);
    if (c.p.isSet("payload")) l.payloadDir = c.p.value("payload");
    ro.payloadDir = l.payloadDir;
    ro.mode = c.p.value("mode");
    ro.prevVersion = c.p.value("prev");
    ro.dryRun = c.p.isSet("dry-run");
    if (c.p.isSet("sections")) { ro.selectionGiven = true; ro.selectedSections = c.p.value("sections").split(u',', Qt::SkipEmptyParts); }
    TraceHost host;
    host.lines = c.p.isSet("trace");
    host.breakOnFail = c.p.isSet("break-on-fail");
    if (c.p.isSet("trace-json")) {
        host.json = std::make_unique<QFile>(c.p.value("trace-json"));
        if (!host.json->open(QIODevice::WriteOnly | QIODevice::Truncate)) { err() << "error: cannot write " << c.p.value("trace-json") << "\n"; return kFail; }
    }
    if (!l.program->activation.keyVar.isEmpty()) host.secretVars << l.program->activation.keyVar;
    for (const QString &s : c.p.values("set")) {   // values given on the command line are known before the run
        const qsizetype eq = s.indexOf(u'=');
        if (eq <= 0) { err() << "error: --set needs NAME=VALUE\n"; return kUsage; }
        ro.presetVars.insert(s.left(eq).toUpper(), QString(s.mid(eq + 1)).replace(u'$', QStringLiteral("$$")));   // data, not script
        host.learn(s.left(eq).toUpper(), s.mid(eq + 1));
    }
    host.on = host.lines || host.breakOnFail || host.json;   // off: no per-op cost
    ro.host = &host;
    const auto r = uds::Interpreter::run(*l.program, ro);
    if (r.ok) host.bar.finish();
    report(r);
    if (r.ok && c.p.isSet("save-log")) {
        QJsonArray a;
        for (const auto &e : r.installLog) a.append(logEntryToJson(e));
        QFile f(c.p.value("save-log"));
        if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(a).toJson()) < 0) { err() << "error: cannot write the install log\n"; return kFail; }
    }
    return r.ok ? kOk : kFail;
}

int cmdUninstall(const QStringList &args)
{
    Cli c;
    QList<QCommandLineOption> o = kCommon;
    o << QCommandLineOption("log", "Install log written by `run --save-log`", "file")
      << QCommandLineOption("instdir", "Install directory", "dir")
      << QCommandLineOption("sandbox", "Redirect system locations below this directory", "dir");
    if (!c.parse(args, o, 1, 1)) return kUsage;
    if (!c.p.isSet("log")) { err() << "error: uninstall needs --log\n"; return kUsage; }
    QFile lf(c.p.value("log"));
    if (!lf.open(QIODevice::ReadOnly)) { err() << "error: cannot read " << c.p.value("log") << "\n"; return kFail; }
    QList<InstallLogEntry> log;
    for (const auto &v : QJsonDocument::fromJson(lf.readAll()).array()) {
        const QJsonObject e = v.toObject();
        log.append(logEntryFromJson(e));
    }
    Loaded l;
    if (!load(c, c.p.positionalArguments()[0], true, &l)) return kFail;
    uds::RunOptions ro = runOptions(c);
    ConsoleHost host;
    ro.host = &host;
    const auto r = uds::Interpreter::uninstall(*l.program, log, ro);
    if (r.ok) host.bar.finish();
    report(r);
    return r.ok ? kOk : kFail;
}

// ---- agent: talk to a running updraftd over its IPC socket -------------------------------------
int cmdAgent(const QStringList &args)
{
    Cli c;
    if (!c.parse(args, {QCommandLineOption("user", "talk to the per-user agent (default: system agent, falling back to user)"),
                        QCommandLineOption("socket", "explicit IPC socket name/path", "name"),
                        QCommandLineOption("json", "print raw JSON"),
                        QCommandLineOption("wait", "install/rollback: follow the job with a progress bar until it ends (exit 1 if it fails)"),
                        QCommandLineOption("tonight", "approve: install in the next maintenance window instead of now"),
                        QCommandLineOption("at", "approve: install at this date and time (local time), e.g. \"2026-12-20 02:00\"", "time")}, 1, 4)) return kUsage;
    const QStringList pos = c.p.positionalArguments();
    const QString sub = pos[0];
    QString method;
    QJsonObject params;
    if (sub == "status") method = "status";
    else if (sub == "products") method = "listProducts";
    else if (sub == "check") method = "checkNow";
    else if (sub == "pause" || sub == "resume") method = sub;
    else if (sub == "history") { method = "history"; if (pos.size() > 1) params["limit"] = pos[1].toInt(); }
    else if (sub == "jobs") { method = "jobs"; if (pos.size() > 1) params["limit"] = pos[1].toInt(); }
    else if (sub == "install" && pos.size() == 3) { method = "install"; params = {{"product", pos[1]}, {"version", pos[2]}}; }
    else if (sub == "rollback" && pos.size() >= 2) { method = "rollback"; params["product"] = pos[1]; if (pos.size() > 2) params["version"] = pos[2]; }
    else if (sub == "cancel" && pos.size() == 2) { method = "cancel"; params["job"] = pos[1].toInt(); }
    else if (sub == "approve" && pos.size() >= 2) {
        method = "approve";
        params = {{"product", pos[1]}, {"when", c.p.isSet("at") ? c.p.value("at") : c.p.isSet("tonight") ? QStringLiteral("window") : QStringLiteral("now")}};
        if (pos.size() > 2) params["version"] = pos[2];
    }
    else if (sub == "launch" && pos.size() >= 2) { method = "launchInstaller"; params["product"] = pos[1]; if (pos.size() > 2) params["version"] = pos[2]; }
    else if (sub == "skip" && pos.size() >= 2) { method = "skip"; params["product"] = pos[1]; if (pos.size() > 2) params["version"] = pos[2]; }
    else { err() << "usage: updraftctl agent status|products|check|pause|resume|history [N]|jobs [N]|install PRODUCT VERSION [--wait]|rollback PRODUCT [VERSION] [--wait]|cancel JOB|approve PRODUCT [VERSION] [--tonight|--at TIME]|launch PRODUCT [VERSION]|skip PRODUCT [VERSION]\n"; return kUsage; }

    QStringList candidates;
    if (c.p.isSet("socket")) candidates << c.p.value("socket");
    else if (c.p.isSet("user")) candidates << paths::ipcSocketName(Scope::User);
    else candidates << paths::ipcSocketName(Scope::System) << paths::ipcSocketName(Scope::User);
    ipc::Client client;
    bool connected = false;
    for (const QString &name : candidates)
        if (client.connect(name.toStdString(), 1500, nullptr)) { connected = true; break; }
    if (!connected) { err() << "error: cannot reach an updraftd agent (tried " << candidates.join(", ") << ")\n"; return kFail; }
    // --wait: listen before asking, so not even the first progress event of the job is missed
    const bool wait = c.p.isSet("wait") && (sub == "install" || sub == "rollback");
    ConsoleProgress bar(wait ? ConsoleProgress::autoMode() : ConsoleProgress::Mode::Off);
    int jobResult = -1;
    int jobId = -1;
    QJsonObject finished;
    if (wait) {
        client.onEvent([&](const std::string &eventName, const base::Json &params_) {
            const QString name = QString::fromStdString(eventName);
            const QJsonObject e = QtJson::toQt(params_).toObject();
            const bool ours = jobId >= 0 ? e.value("job").toInt() == jobId
                                         : e.value("product").toString() == params.value("product").toString() &&
                                               (params.value("version").toString().isEmpty() || e.value("version").toString() == params.value("version").toString());
            if (!ours) return;
            jobId = e.value("job").toInt();
            if (name == u"jobProgress") {
                QString stage = e.value("detail").toString();
                if (const QString t = e.value("item").toString(); !t.isEmpty()) stage += QStringLiteral(" · ") + t;
                bar.update(e.value("progress").toDouble(), stage);
            } else if (name == u"jobFinished") {
                finished = e;
                jobResult = e.value("ok").toBool() ? kOk : kFail;
                if (jobResult == kOk) bar.finish();
            }
        });
    }
    const ipc::Reply replyStd = client.call(method.toStdString(), QtJson::fromQt(params), 15000);
    if (replyStd.failed()) { err() << "error: " << QString::fromStdString(replyStd.error) << "\n"; return kFail; }
    const struct { QJsonObject result; } reply{QtJson::toQt(replyStd.result).toObject()};
    if (wait) {
        if (jobResult < 0 && client.wait([&] { return jobResult >= 0; }) == ipc::Client::Wait::Closed) {
            jobResult = kFail;
            finished = {{"error", "the agent went away"}};
        }
        const QString took = formatDuration(finished.value("seconds").toDouble(-1));
        if (jobResult == kOk) out() << finished.value("kind").toString() << " " << finished.value("product").toString() << " " << finished.value("version").toString() << ": done in " << took << "\n";
        else err() << "error: " << finished.value("error").toString() << "\n";
        return jobResult;
    }
    if (sub == "jobs" && !c.p.isSet("json")) {
        for (const QJsonValue &v : reply.result.value("jobs").toArray()) {
            const QJsonObject j = v.toObject();
            const QString state = j.value("state").toString();
            const double f = state == u"succeeded" ? 1.0 : j.value("progress").toDouble();
            const double secs = j.value("seconds").toDouble(-1);
            out() << QStringLiteral("#%1  %2  %3  %4 %5%6  %7  %8  %9\n")
                         .arg(j.value("job").toInt())
                         .arg(QDateTime::fromString(j.value("started").toString(), Qt::ISODateWithMs).toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                              j.value("product").toString(), j.value("kind").toString(),
                              j.value("from").toString().isEmpty() ? QString() : j.value("from").toString() + QStringLiteral(" -> "), j.value("version").toString(),
                              state.leftJustified(10), secs >= 0 ? formatDuration(secs) : QStringLiteral("running"), textProgressBar(f, 20));
        }
        return kOk;
    }
    if (c.p.isSet("json") || sub == "status" || sub == "products" || sub == "history")
        out() << QJsonDocument(reply.result).toJson(QJsonDocument::Indented);
    else out() << "ok\n";
    return kOk;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName("updraftctl");
    QStringList args = app.arguments();
    if (args.size() < 2 || args[1] == "-h" || args[1] == "--help" || args[1] == "help") { usage(); return args.size() < 2 ? kUsage : kOk; }
    const QString cmd = args[1];
    QStringList rest = args.mid(1);
    rest[0] = QStringLiteral("updraftctl ") + cmd;
    if (cmd == "compile") return cmdCompile(rest);
    if (cmd == "lint") return cmdLint(rest);
    if (cmd == "package") return cmdPackage(rest);
    if (cmd == "inspect") return cmdInspect(rest);
    if (cmd == "sfx") return cmdSfx(rest);
    if (cmd == "deb") { out().flush(); return cmdDeb(QtText::toStd(rest.mid(1))); }
    if (cmd == "rpm") { out().flush(); return cmdRpm(QtText::toStd(rest.mid(1))); }
#ifdef UPDRAFT_MAC_PACKAGING
    if (cmd == "macapp") { out().flush(); return MacPackaging::app(QtText::toStd(rest.mid(1))); }
    if (cmd == "dmg") { out().flush(); return MacPackaging::dmg(QtText::toStd(rest.mid(1))); }
    if (cmd == "pkg") { out().flush(); return MacPackaging::pkg(QtText::toStd(rest.mid(1))); }
#endif
    if (cmd == "agent") return cmdAgent(rest);
    if (cmd == "fleet") { out().flush(); return FleetCommand::run(QtText::toStd(rest.mid(1))); }
    if (cmd == "keygen") { out().flush(); return PublishCommands::keygen(QtText::toStd(rest.mid(1))); }
    if (cmd == "delta") { out().flush(); return PublishCommands::delta(QtText::toStd(rest.mid(1))); }
    if (cmd == "sign-package") { out().flush(); return PublishCommands::signPackage(QtText::toStd(rest.mid(1))); }
    if (cmd == "release") { out().flush(); return PublishCommands::release(QtText::toStd(rest.mid(1))); }
    if (cmd == "external") { out().flush(); return ExternalCommand::run(QtText::toStd(rest.mid(1))); }
    if (cmd == "policy") { out().flush(); return PublishCommands::policy(QtText::toStd(rest.mid(1))); }
    if (cmd == "verify") { out().flush(); return PublishCommands::verify(QtText::toStd(rest.mid(1))); }
    if (cmd == "run") return cmdRun(rest);
    if (cmd == "grammar") return cmdGrammar(rest);
    if (cmd == "uninstall") return cmdUninstall(rest);
    if (cmd == "version" || cmd == "--version") { out() << "updraftctl (UDS format " << uds::Program::kFormat << ")\n"; return kOk; }
    err() << "error: unknown command '" << cmd << "'\n";
    usage();
    return kUsage;
}
