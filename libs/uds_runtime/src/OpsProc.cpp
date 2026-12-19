#include "BuiltinOps.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/core/QtText.h"

#include <QFileInfo>

#include <algorithm>
#include <climits>

namespace updraft::uds {

using base::Process;

namespace {
constexpr qint64 kDefaultTimeoutMs = 10 * 60 * 1000;
constexpr std::size_t kMaxCapture = 1024 * 1024;

struct Command {
    std::string program;
    std::vector<std::string> args;

    static bool split(const QString &cmd, Command *out, QString *err)
    {
        std::vector<std::string> parts = Process::splitCommand(cmd.toStdString());
        if (parts.empty()) { *err = QStringLiteral("empty command"); return false; }
        out->program = parts.front();
        out->args.assign(parts.begin() + 1, parts.end());
        return true;
    }
};

std::string workDir(const OpEnv &env)
{
    const QString d = env.outDir();
    return !d.isEmpty() && QFileInfo(d).isDir() ? d.toStdString() : std::string();
}

QString trimmedNewlines(std::string s)
{
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    return QtText::fromStd(s);
}

// Runs to completion (or timeout / cancel). Output is only collected when `capture` is set; stderr is discarded.
OpOutcome runProcess(OpEnv &env, const QString &cmd, qint64 timeoutMs, bool capture, int *exitCode, QString *output)
{
    Command c;
    QString err;
    if (!Command::split(cmd, &c, &err)) return OpOutcome::fail(err);
#ifndef _WIN32
    if (env.os == u"windows") std::replace(c.program.begin(), c.program.end(), '\\', '/');   // a Windows script emulated in a sandbox on POSIX (tests)
#endif
    const QString program = QtText::fromStd(c.program);
    Process::Options o;
    o.timeoutMs = int(std::min<qint64>(timeoutMs, INT_MAX));
    o.discardOutput = !capture;
    o.mergeStderr = false;
    o.discardStderr = true;
    o.maxOutput = kMaxCapture;
    o.workingDir = workDir(env);
    o.cancelled = [&env] { return env.host.cancelled(); };
    const Process::Outcome r = Process::run(c.program, c.args, o);
    if (!r.started) return OpOutcome::fail(QStringLiteral("cannot start '%1': %2").arg(program, QtText::fromStd(r.error)));
    if (r.outputTooLarge) return OpOutcome::fail(QStringLiteral("output of '%1' exceeds 1 MiB").arg(program));
    if (r.cancelled) return OpOutcome::fail(QStringLiteral("cancelled"));
    if (r.timedOut) return OpOutcome::fail(QStringLiteral("'%1' timed out").arg(program));
    if (r.crashed) return OpOutcome::fail(QStringLiteral("'%1' crashed").arg(program));
    *exitCode = r.exitCode;
    if (output) *output = trimmedNewlines(r.output);
    return {};
}

qint64 timeoutOf(const OpArgs &a)
{
    bool ok = false;
    const qint64 t = a.flagValue(QStringLiteral("timeout")).toLongLong(&ok);
    return ok && t > 0 ? t : kDefaultTimeoutMs;
}

OpOutcome opExec(OpEnv &env, const OpArgs &a)
{
    Command cmd;
    QString err;
    if (!Command::split(a.a[0], &cmd, &err)) return OpOutcome::fail(err);
    if (!env.record(QStringLiteral("Exec"), {a.a[0]}, {}, true)) return env.abortOutcome();
    std::string why;
    if (!Process::startDetached(cmd.program, cmd.args, workDir(env), &why)) return OpOutcome::fail(QStringLiteral("cannot start '%1'").arg(QtText::fromStd(cmd.program)));
    return {};
}

OpOutcome opExecWait(OpEnv &env, const OpArgs &a)
{
    if (!env.record(QStringLiteral("ExecWait"), {a.a[0]}, {}, true)) return env.abortOutcome();
    int code = 0;
    OpOutcome o = runProcess(env, a.a[0], timeoutOf(a), false, &code, nullptr);
    if (!o.ok) return o;
    if (a.a.size() > 1 && !a.a[1].isEmpty()) env.setVar(a.a[1], QString::number(code));
    else if (code != 0) return OpOutcome::fail(QStringLiteral("'%1' exited with code %2").arg(a.a[0]).arg(code));
    return {};
}

OpOutcome opExecCapture(OpEnv &env, const OpArgs &a)
{
    if (!env.record(QStringLiteral("ExecCapture"), {a.a[0]}, {}, true)) return env.abortOutcome();
    int code = 0;
    QString out;
    OpOutcome o = runProcess(env, a.a[0], timeoutOf(a), true, &code, &out);
    if (!o.ok) return o;
    env.setVar(a.a[1], out);
    if (a.a.size() > 2 && !a.a[2].isEmpty()) env.setVar(a.a[2], QString::number(code));
    else if (code != 0) return OpOutcome::fail(QStringLiteral("'%1' exited with code %2").arg(a.a[0]).arg(code));
    return {};
}

OpOutcome opReadEnvStr(OpEnv &env, const OpArgs &a)
{
    std::string value;
    const bool has = base::Platform::envVar(a.a[1].toStdString(), &value);
    env.setVar(a.a[0], QtText::fromStd(value));
    env.setVar(QStringLiteral("LASTERROR"), has ? QStringLiteral("0") : QStringLiteral("1"));
    return {};
}

} // namespace

void registerProcOps(OpRegistry &m)
{
    m.add(QStringLiteral("exec"), opExec);
    m.add(QStringLiteral("execwait"), opExecWait);
    m.add(QStringLiteral("execcapture"), opExecCapture);
    m.add(QStringLiteral("readenvstr"), opReadEnvStr);
}

} // namespace updraft::uds
