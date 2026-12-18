#include "updraft/agent/ExternalInstaller.h"

#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>

namespace updraft::agent {

namespace {

struct TypeRule {
    InstallerSpec::Type type;
    const char *onlyOn;                // "" = anywhere
    const char *program;               // "" = the installer file itself
    QStringList args;                  // defaults; {file} and {root} are filled in
};

const QList<TypeRule> &rules()
{
    static const QList<TypeRule> table = {
        {InstallerSpec::Type::Msi, "windows", "msiexec", {"/i", "{file}", "/qn", "/norestart"}},
        {InstallerSpec::Type::Nsis, "", "", {"/S"}},
        {InstallerSpec::Type::Inno, "windows", "", {"/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/SP-"}},
        {InstallerSpec::Type::Pkg, "macos", "/usr/sbin/installer", {"-pkg", "{file}", "-target", "/"}},
        // Qt Installer Framework: licences accepted ahead of time, every question answered with its default, no prompt to continue.
        {InstallerSpec::Type::Qtifw, "", "", {"--accept-licenses", "--accept-obligations", "--default-answer", "--confirm-command", "install"}},
        {InstallerSpec::Type::Custom, "", "", {}},
    };
    return table;
}

QString sha256Of(const QString &path, qint64 *size)
{
    QFile f(path);
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!f.open(QIODevice::ReadOnly) || !h.addData(&f)) return {};
    *size = f.size();
    return QString::fromLatin1(h.result().toHex());
}

QString lastLines(const QByteArray &output, int maxChars)
{
    QString s = QString::fromUtf8(output).trimmed();
    if (s.size() > maxChars) s = QStringLiteral("…") + s.right(maxChars);
    return s;
}

} // namespace

QString ExternalInstaller::expand(const QString &arg, const QString &file, const QString &root)
{
    QString out = arg;
    return out.replace(QStringLiteral("{file}"), file).replace(QStringLiteral("{root}"), root);
}

std::optional<ExternalInstaller::Command> ExternalInstaller::command(const InstallerSpec &spec, const QString &file, const QString &os, QString *why)
{
    for (const TypeRule &r : rules()) {
        if (r.type != spec.type) continue;
        const QString only = QString::fromLatin1(r.onlyOn);
        if (!only.isEmpty() && only != os) { *why = QStringLiteral("%1 installers run on %2 only").arg(InstallerSpec::typeName(spec.type), only); return std::nullopt; }
        QStringList args = spec.args.isEmpty() ? r.args : spec.args;
        if (spec.args.isEmpty() && spec.type == InstallerSpec::Type::Qtifw && !spec.root.isEmpty()) args << QStringLiteral("--root") << QStringLiteral("{root}");
        const bool needsRoot = args.join(u' ').contains(u"{root}");
        if (needsRoot && spec.root.isEmpty()) { *why = QStringLiteral("the arguments use {root} but the manifest names no root"); return std::nullopt; }
        Command c;
        c.program = r.program[0] ? QString::fromLatin1(r.program) : file;
        for (const QString &a : args) c.args << expand(a, file, spec.root);
        return c;
    }
    *why = QStringLiteral("unknown installer type");
    return std::nullopt;
}

// Enough to run an installer, nothing that steers it: no inherited LD_PRELOAD, DYLD_*, PATH entries or proxy credentials.
QProcessEnvironment ExternalInstaller::cleanEnvironment(const QString &os)
{
    const QProcessEnvironment sys = QProcessEnvironment::systemEnvironment();
    QProcessEnvironment env;
    const QStringList keep = os == u"windows" ? QStringList{"SystemRoot", "windir", "ProgramData", "ProgramFiles", "ProgramFiles(x86)", "ProgramW6432", "TEMP", "TMP", "ComSpec", "USERPROFILE", "APPDATA", "LOCALAPPDATA"}
                                              : QStringList{"HOME", "LANG", "LC_ALL", "TMPDIR", "USER", "LOGNAME"};
    for (const QString &k : keep) if (sys.contains(k)) env.insert(k, sys.value(k));
    if (os == u"windows") env.insert(QStringLiteral("PATH"), sys.value(QStringLiteral("SystemRoot")) + QStringLiteral("\\System32;") + sys.value(QStringLiteral("SystemRoot")));
    else env.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin:/bin:/usr/sbin:/sbin"));
    return env;
}

ExternalResult ExternalInstaller::run(const InstallerSpec &spec, const QString &file, const QString &sha256, qint64 size, const QString &os, const Host &host)
{
    ExternalResult res;
    qint64 actualSize = 0;
    if (sha256Of(file, &actualSize) != sha256.toLower() || actualSize != size) { res.error = QStringLiteral("the downloaded installer no longer matches the signed manifest; not running it"); return res; }
    QString why;
    const auto cmd = command(spec, file, os, &why);
    if (!cmd) { res.error = why; return res; }
#ifndef Q_OS_WIN
    QFile::setPermissions(file, QFile::permissions(file) | QFileDevice::ExeOwner);   // the agent's private copy
#endif
    QTemporaryDir work;   // the installer's working directory: not the cache, not the install location
    QProcess p;
    p.setProgram(cmd->program);
    p.setArguments(cmd->args);
    p.setProcessEnvironment(cleanEnvironment(os));
    p.setProcessChannelMode(QProcess::MergedChannels);
    if (work.isValid()) p.setWorkingDirectory(work.path());
    p.start(QIODevice::ReadOnly);
    if (!p.waitForStarted(30000)) { res.error = QStringLiteral("cannot start the installer: %1").arg(p.errorString()); return res; }
    QDeadlineTimer deadline(qint64(spec.timeoutMinutes) * 60 * 1000);
    QByteArray tail, pending;
    const auto drain = [&] {
        const QByteArray b = p.readAllStandardOutput();
        pending += b;
        tail += b;
        if (tail.size() > kMaxCapture) tail = tail.right(kMaxCapture);
        for (int nl; (nl = pending.indexOf('\n')) >= 0; pending.remove(0, nl + 1))
            if (host.line) host.line(QString::fromUtf8(pending.left(nl)).trimmed().left(400));
        if (pending.size() > 4096) pending.clear();   // a line with no end: not worth keeping
    };
    while (!p.waitForFinished(100)) {
        drain();
        if (host.cancel && host.cancel->load()) { p.kill(); p.waitForFinished(5000); res.error = QStringLiteral("cancelled; the installer was stopped part-way and may have left a partial install"); return res; }
        if (deadline.hasExpired()) { p.kill(); p.waitForFinished(5000); res.error = QStringLiteral("the installer did not finish in %1 minutes and was stopped").arg(spec.timeoutMinutes); return res; }
    }
    drain();
    if (p.exitStatus() != QProcess::NormalExit) { res.error = QStringLiteral("the installer crashed"); return res; }
    res.exitCode = p.exitCode();
    if (spec.successCodes.contains(res.exitCode)) { res.ok = true; return res; }
    if (spec.rebootCodes.contains(res.exitCode)) { res.ok = true; res.rebootRequired = true; return res; }
    const QString out = lastLines(tail, 400);
    res.error = QStringLiteral("the installer exited with code %1%2").arg(res.exitCode).arg(out.isEmpty() ? QString() : QStringLiteral(": ") + out);
    return res;
}

} // namespace updraft::agent
