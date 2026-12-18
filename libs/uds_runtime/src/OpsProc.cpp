#include "BuiltinOps.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QProcess>

namespace updraft::uds {

namespace {
constexpr qint64 kDefaultTimeoutMs = 10 * 60 * 1000;
constexpr qint64 kMaxCapture = 1024 * 1024;

bool split(const QString &cmd, QString *program, QStringList *args, QString *err)
{
    QStringList parts = QProcess::splitCommand(cmd);
    if (parts.isEmpty()) { *err = QStringLiteral("empty command"); return false; }
    *program = parts.takeFirst();
    *args = parts;
    return true;
}

QString workDir(const OpEnv &env)
{
    const QString d = env.outDir();
    return !d.isEmpty() && QFileInfo(d).isDir() ? d : QString();
}

// Runs to completion (or timeout / cancel). Output is only collected when `capture` is set.
OpOutcome runProcess(OpEnv &env, const QString &cmd, qint64 timeoutMs, bool capture, int *exitCode, QString *output)
{
    QString program, err;
    QStringList args;
    if (!split(cmd, &program, &args, &err)) return OpOutcome::fail(err);
#ifndef Q_OS_WIN
    if (env.os == u"windows") program.replace(u'\\', u'/');   // a Windows script emulated in a sandbox on POSIX (tests)
#endif
    QProcess p;
    p.setProgram(program);
    p.setArguments(args);
    if (!workDir(env).isEmpty()) p.setWorkingDirectory(workDir(env));
    if (!capture) p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(QIODevice::ReadOnly);
    if (!p.waitForStarted(10000)) return OpOutcome::fail(QStringLiteral("cannot start '%1': %2").arg(program, p.errorString()));
    QDeadlineTimer deadline(timeoutMs);
    QByteArray out;
    while (!p.waitForFinished(50)) {
        if (capture) {
            out += p.readAllStandardOutput();
            if (out.size() > kMaxCapture) { p.kill(); p.waitForFinished(2000); return OpOutcome::fail(QStringLiteral("output of '%1' exceeds 1 MiB").arg(program)); }
        }
        if (env.host.cancelled()) { p.kill(); p.waitForFinished(2000); return OpOutcome::fail(QStringLiteral("cancelled")); }
        if (deadline.hasExpired()) { p.kill(); p.waitForFinished(2000); return OpOutcome::fail(QStringLiteral("'%1' timed out").arg(program)); }
        if (p.state() == QProcess::NotRunning) break;
    }
    if (capture) out += p.readAllStandardOutput();
    if (p.exitStatus() != QProcess::NormalExit) return OpOutcome::fail(QStringLiteral("'%1' crashed").arg(program));
    *exitCode = p.exitCode();
    if (output) {
        QString s = QString::fromUtf8(out);
        while (s.endsWith(u'\n') || s.endsWith(u'\r')) s.chop(1);
        *output = s;
    }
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
    QString program, err;
    QStringList args;
    if (!split(a.a[0], &program, &args, &err)) return OpOutcome::fail(err);
    if (!env.record(QStringLiteral("Exec"), {a.a[0]}, {}, true)) return env.abortOutcome();
    if (!QProcess::startDetached(program, args, workDir(env))) return OpOutcome::fail(QStringLiteral("cannot start '%1'").arg(program));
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
    const bool has = qEnvironmentVariableIsSet(a.a[1].toUtf8().constData());
    env.setVar(a.a[0], has ? qEnvironmentVariable(a.a[1].toUtf8().constData()) : QString());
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
