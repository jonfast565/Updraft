#pragma once
#include "updraft/core/QtJson.h"
// Internal: the execution engine behind Interpreter (not installed).
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/FsUtil.h"
#include "updraft/uds/OpApi.h"
#include "updraft/uds/OpTable.h"
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QUuid>
#include <algorithm>

namespace updraft::uds::internal {


enum class Flow { Next, Return, Quit, Fail, Crash, Cancel };

inline bool isControlOp(std::string_view op)
{
    return op == "__jmp" || op == "__jf" || op == "Call" || op == "Return" || op == "Abort" || op == "Quit";
}

class Machine {
public:
    Machine(const Program &p, const RunOptions &o, Host &h, Journal &j)
        : prog(p), opt(o), host(h), env(o, p, h, j, o.system, vars, log)
    {
    }

    const Program &prog;
    const RunOptions &opt;
    Host &host;
    QMap<QString, QString> vars;
    InstallLog log;
    OpEnv env;

    // result bookkeeping
    QString error;
    QString errorFile;
    int errorLine = 0;
    int opCounter = 0;
    int opEstimate = 1;
    qint64 steps = 0;
    int jump = -1;
    QStringList warnings;

    void init(const QString &mode)
    {
        const SystemContext &s = opt.system;
        auto put = [&](const char *k, const std::string &v) { vars.insert(QLatin1String(k), QDir::cleanPath(normalizePath(QString::fromStdString(v)))); };
        put("TEMP", s.temp);
        put("HOME", s.home);
        put("PROGRAMFILES", s.programFiles);
        put("PROGRAMFILES64", s.programFiles64);
        put("APPDATA", s.appData);
        put("LOCALAPPDATA", s.localAppData);
        put("DESKTOP", s.desktop);
        // all users' Start Menu when the installer runs elevated (a per-user one would only show for the admin account)
        put("SMPROGRAMS", prog.execLevel == "admin" && !s.commonStartMenuPrograms.empty() ? s.commonStartMenuPrograms : s.startMenuPrograms);
        put("PROGRAMDATA", s.programData);
        // the standard place for applications, by who installs: the same script works on every OS
        put("APPDIR", prog.execLevel == "admin" && !s.appDirAdmin.empty() ? s.appDirAdmin : s.appDirUser);
        vars.insert(QStringLiteral("EXEDIR"), opt.exeDir);
        vars.insert(QStringLiteral("PREV_VERSION"), opt.prevVersion);
        vars.insert(QStringLiteral("INSTALL_MODE"), mode);
        vars.insert(QStringLiteral("NAME"), QString::fromStdString(prog.name));
        vars.insert(QStringLiteral("VERSION"), QString::fromStdString(prog.version));
        vars.insert(QStringLiteral("PRODUCT"), QString::fromStdString(prog.product));
        vars.insert(QStringLiteral("ACTIVATION"), opt.activation);
        vars.insert(QStringLiteral("LASTERROR"), QString());
        vars.insert(QStringLiteral("INSTDIR"), QString());
        vars.insert(QStringLiteral("OUTDIR"), QString());
        for (const std::string &v : prog.vars) vars.insert(QString::fromStdString(v), QString());
        for (const auto &[name, texts] : prog.langStrings) vars.insert(QString::fromStdString(name), QString::fromStdString(prog.langText(name, opt.language.toStdString())));
        for (int i = 0; i <= 9; ++i) {
            vars.insert(QString::number(i), QString());
            vars.insert(QStringLiteral("R%1").arg(i), QString());
        }
        env.os = QString::fromStdString(prog.os());
        env.dry = opt.dryRun;
    }

    bool resolveInstDir(QString *err)
    {
        QString dir = opt.instDir;
        if (dir.isEmpty()) {
            const auto v = expand(QString::fromStdString(prog.installDir), err);
            if (!v) return false;
            dir = *v;
        }
        if (dir.isEmpty()) { *err = QStringLiteral("no installation directory (script has no InstallDir)"); return false; }
        const QString clean = QDir::cleanPath(normalizePath(dir));
        vars.insert(QStringLiteral("INSTDIR"), clean);
        vars.insert(QStringLiteral("OUTDIR"), clean);
        return true;
    }

    // Values collected before the run (custom wizard pages, --set NAME=VALUE) for variables the script declared.
    bool applyPresets(QString *err)
    {
        for (auto it = opt.presetVars.cbegin(); it != opt.presetVars.cend(); ++it) {
            const QString k = it.key().toUpper();
            if (std::find(prog.vars.begin(), prog.vars.end(), k.toStdString()) == prog.vars.end()) continue;
            const auto v = expand(it.value(), err);
            if (!v) return false;
            vars.insert(k, *v);
        }
        return true;
    }

    std::optional<QString> expand(const QString &s, QString *err)
    {
        return interpolate(s, [this](const QString &n) -> std::optional<QString> {
            const auto it = vars.constFind(n);
            if (it == vars.cend()) return std::nullopt;
            return *it;
        }, err);
    }

    void setError(const Instr &in, const QString &msg)
    {
        error = msg;
        errorLine = in.line;
        errorFile = sourcePath(in.file);
    }

    // The script file an instruction came from: full path, and its file name.
    QString sourcePath(int file) const { return file >= 0 && file < int(prog.sources.size()) ? QString::fromStdString(prog.sources[file]) : QString(); }
    QString sourceName(int file) const { return QFileInfo(sourcePath(file)).fileName(); }

    // ---------- conditions ----------
    std::optional<bool> eval(const base::Json &c, QString *err)
    {
        const std::string &k = c["k"].asString();
        if (k == "const") return c["v"].asBool();
        if (k == "not") {
            const auto v = eval(c["c"], err);
            return v ? std::optional<bool>(!*v) : std::nullopt;
        }
        if (k == "and" || k == "or") {
            const bool isAnd = k == "and";
            for (const base::Json &t : c["c"].array()) {
                const auto v = eval(t, err);
                if (!v) return std::nullopt;
                if (*v != isAnd) return *v;   // short circuit
            }
            return isAnd;
        }
        if (k == "pred") {
            const std::string &n = c["n"].asString();
            if (n == "Silent") return opt.silent;
            const auto a = expand(QString::fromStdString(c["a"].asString()), err);
            if (!a) return std::nullopt;
            const QFileInfo fi(env.path(*a));
            if (n == "FileExists") return fi.isFile() || fi.isSymLink();
            if (n == "DirExists") return fi.isDir();
            *err = QStringLiteral("unknown predicate %1").arg(QString::fromStdString(n));
            return std::nullopt;
        }
        if (k == "cmp") {
            const auto a = expand(QString::fromStdString(c["a"].asString()), err);
            const auto b = a ? expand(QString::fromStdString(c["b"].asString()), err) : std::nullopt;
            if (!a || !b) return std::nullopt;
            const QString op = QString::fromStdString(c["op"].asString());
            if (op.startsWith(u'V')) {
                const auto r = compareVersions(op, *a, *b);
                if (!r) warnings << QStringLiteral("version comparison with a non-version value ('%1' %2 '%3') is false").arg(*a, op, *b);
                return r.value_or(false);
            }
            return compareValues(op, *a, *b);
        }
        *err = QStringLiteral("unknown condition kind '%1'").arg(QString::fromStdString(k));
        return std::nullopt;
    }

    // ---------- tracing ----------
    TraceEvent traceBase(const Instr &in, const QString &kind) const
    {
        TraceEvent e;
        e.file = sourceName(in.file);
        e.line = in.line;
        e.kind = kind;
        e.op = QString::fromStdString(in.op);
        return e;
    }
    void traceOp(const Instr &in, const QStringList &args, const OpOutcome &o, const QMap<QString, QString> &before, int rowsBefore)
    {
        TraceEvent e = traceBase(in, QStringLiteral("op"));
        e.args = args;
        e.ok = o.ok;
        e.error = o.error;
        e.journalRowsBefore = rowsBefore;
        e.journalRowsAfter = env.rows;
        for (auto it = vars.cbegin(); it != vars.cend(); ++it)
            if (before.value(it.key()) != it.value()) e.changed.append({it.key(), it.value()});
        if (!o.ok && !in.nofail) e.vars = vars;
        host.trace(e);
    }

    // ---------- execution ----------
    Flow executeOp(const Instr &in)
    {
        const QString op = QString::fromStdString(in.op);
        const OpSpec *spec = OpTable::find(in.op);
        const OpImpl *impl = nullptr;
        if (spec) {
            impl = (opt.ops ? *opt.ops : OpRegistry::shared()).find(op);
        }
        if (!spec || !impl) { setError(in, QStringLiteral("unknown operation '%1'").arg(op)); return Flow::Fail; }
        if (host.cancelled()) { setError(in, QStringLiteral("cancelled")); return Flow::Cancel; }

        OpArgs a;
        if (!in.data.isNull()) a.data = QtJson::toQt(in.data);
        // flag values are script text like arguments (/icon "$INSTDIR/app.ico", /modify "... $INSTDIR")
        for (const auto &[name, raws] : in.flags) {
            QStringList vals;
            for (const std::string &raw : raws) {
                QString err;
                const auto v = expand(QString::fromStdString(raw), &err);
                if (!v) { setError(in, err); return Flow::Fail; }
                vals << *v;
            }
            a.flags.insert(QString::fromStdString(name), vals);
        }
        for (int i = 0; i < int(in.args.size()); ++i) {
            const QString raw = QString::fromStdString(in.args[i]);
            if (spec->isOutVar(i) || spec->isLabel(i)) { a.a << raw; continue; }
            QString err;
            const auto v = expand(raw, &err);
            if (!v) { setError(in, err); return Flow::Fail; }
            a.a << *v;
        }

        const int idx = opCounter++;
        env.opIndex = idx;
        host.progress(idx, std::max(opEstimate, idx + 1), op + (a.a.isEmpty() ? QString() : u' ' + a.a.first()));

        if (opt.dryRun && spec->mutating) {
            if (host.wantsTrace()) {
                TraceEvent e = traceBase(in, QStringLiteral("op"));
                e.args = a.a;
                e.dryRun = true;
                host.trace(e);
            }
            host.detail(QStringLiteral("[dry-run] %1 %2").arg(op, a.a.join(u' ')));
            if (in.op == "SetOutPath") vars.insert(QStringLiteral("OUTDIR"), env.path(a.a[0]));   // relative paths keep resolving
            return Flow::Next;
        }
        if (opt.fault.crashAtOp == idx && opt.fault.crashBeforeExecute && !spec->mutating) return Flow::Crash;

        const bool tracing = host.wantsTrace();
        QMap<QString, QString> before;
        const int rowsBefore = env.rows;
        if (tracing) before = vars;
        const OpOutcome o = (*impl)(env, a);
        if (tracing) traceOp(in, a.a, o, before, rowsBefore);
        if (o.crash) return Flow::Crash;
        // "crash before execute" on an op that never reached its journal write (nothing to do) still counts
        if (opt.fault.crashAtOp == idx && opt.fault.crashBeforeExecute) return Flow::Crash;
        if (!o.ok) {
            if (!in.nofail) { setError(in, QStringLiteral("%1: %2").arg(op, o.error)); return Flow::Fail; }
            warnings << QStringLiteral("%1:%2: %3 failed (ignored): %4").arg(sourceName(in.file)).arg(in.line).arg(op, o.error);
            vars.insert(QStringLiteral("LASTERROR"), QStringLiteral("1"));
        } else if (o.jump >= 0) {
            bool ok = false;
            const int t = a.a.value(o.jump).toInt(&ok);
            if (ok) jump = t;
        }
        if (opt.fault.crashAtOp == idx && !opt.fault.crashBeforeExecute) return Flow::Crash;
        if (opt.fault.failAtOp == idx) { setError(in, QStringLiteral("injected failure after op %1").arg(idx)); return Flow::Fail; }
        return Flow::Next;
    }

    Flow runCode(const std::vector<Instr> &code, int depth)
    {
        int pc = 0;
        while (pc >= 0 && pc < int(code.size())) {
            if (++steps > opt.maxSteps) { setError(code[pc], QStringLiteral("script exceeded the step limit (infinite loop?)")); return Flow::Fail; }
            const Instr &in = code[pc];
            if (in.op == "__jmp") { pc = in.target; continue; }
            if (in.op == "__jf") {
                QString err;
                const auto b = eval(in.data, &err);
                if (!b) { setError(in, err); return Flow::Fail; }
                if (host.wantsTrace()) {
                    TraceEvent e = traceBase(in, QStringLiteral("if"));
                    e.op = QStringLiteral("If");
                    e.ok = *b;
                    host.trace(e);
                }
                pc = *b ? pc + 1 : in.target;
                continue;
            }
            if (in.op == "Return") return Flow::Return;
            if (in.op == "Quit") return Flow::Quit;
            if (in.op == "Abort") {
                QString err, msg = QStringLiteral("aborted by script");
                if (!in.args.empty()) { const auto m = expand(QString::fromStdString(in.args[0]), &err); if (m) msg = *m; }
                setError(in, msg);
                return Flow::Fail;
            }
            if (in.op == "Call") {
                if (depth >= 64) { setError(in, QStringLiteral("call depth exceeded (recursion?)")); return Flow::Fail; }
                if (in.target < 0 || in.target >= int(prog.functions.size())) { setError(in, QStringLiteral("bad call target")); return Flow::Fail; }
                const Flow f = runCode(prog.functions[in.target].code, depth + 1);
                if (f != Flow::Next && f != Flow::Return) return f;
                ++pc;
                continue;
            }
            jump = -1;
            const Flow f = executeOp(in);
            if (f != Flow::Next) return f;
            pc = jump >= 0 ? jump : pc + 1;
        }
        return Flow::Next;
    }

    Flow runCallback(const QString &name)
    {
        const int i = prog.functionIndex(name.toStdString());
        if (i < 0) return Flow::Next;
        const Flow f = runCode(prog.functions[i].code, 0);
        return f == Flow::Return ? Flow::Next : f;
    }

    static int countOps(const std::vector<Instr> &c)
    {
        int n = 0;
        for (const Instr &i : c) if (!isControlOp(i.op)) ++n;
        return n;
    }
};

} // namespace updraft::uds::internal
