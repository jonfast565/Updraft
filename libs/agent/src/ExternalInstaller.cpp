#include "updraft/agent/ExternalInstaller.h"

#include <algorithm>

#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>

namespace updraft::agent {

namespace {
// The manifest's std types, as the QProcess code below wants them.
class Std {
public:
    static QString q(const std::string &s) { return QString::fromStdString(s); }
    static QStringList q(const std::vector<std::string> &l)
    {
        QStringList r;
        for (const std::string &s : l) r << q(s);
        return r;
    }
    static bool has(const std::vector<int> &codes, int c) { return std::find(codes.begin(), codes.end(), c) != codes.end(); }
};
} // namespace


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

// pkgutil and codesign print the signer as "Developer ID ...: Name (TEAMID)" or "TeamIdentifier=TEAMID".
QString ExternalInstaller::teamIdFrom(const QString &out)
{
    static const QRegularExpression ident(QStringLiteral("TeamIdentifier=([A-Z0-9]{10})")), cert(QStringLiteral("Developer ID [A-Za-z ]+: [^\\n]*\\(([A-Z0-9]{10})\\)"));
    for (const QRegularExpression &re : {ident, cert})
        if (const auto m = re.match(out); m.hasMatch()) return m.captured(1);
    return {};
}

bool ExternalInstaller::verifySigner(const InstallerSpec::Signer &signer, const QString &file, const QString &os, QString *why)
{
    if (os != u"macos") { *why = QStringLiteral("the manifest names a vendor signer, which this agent can only check on macOS; refusing to run it unchecked"); return false; }
    if (signer.teamId.empty()) { *why = QStringLiteral("only a Team ID can be checked on macOS; the manifest names just a subject"); return false; }
    const bool pkg = file.endsWith(u".pkg", Qt::CaseInsensitive);
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    if (pkg) p.start(QStringLiteral("/usr/sbin/pkgutil"), {QStringLiteral("--check-signature"), file});
    else p.start(QStringLiteral("/usr/bin/codesign"), {QStringLiteral("-dv"), QStringLiteral("--verbose=2"), file});
    if (!p.waitForFinished(60000)) { p.kill(); *why = QStringLiteral("the signature check did not finish"); return false; }
    const QString out = QString::fromUtf8(p.readAll());
    if (p.exitCode() != 0) { *why = QStringLiteral("the installer is not validly signed"); return false; }
    if (teamIdFrom(out) != Std::q(signer.teamId)) { *why = QStringLiteral("the installer is signed by team %1, not the %2 the manifest names").arg(teamIdFrom(out).isEmpty() ? QStringLiteral("(unknown)") : teamIdFrom(out), Std::q(signer.teamId)); return false; }
    return true;
}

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
        if (!only.isEmpty() && only != os) { *why = QStringLiteral("%1 installers run on %2 only").arg(Std::q(InstallerSpec::typeName(spec.type)), only); return std::nullopt; }
        QStringList args = spec.args.empty() ? r.args : Std::q(spec.args);
        if (spec.args.empty() && spec.type == InstallerSpec::Type::Qtifw && !spec.root.empty()) args << QStringLiteral("--root") << QStringLiteral("{root}");
        const bool needsRoot = args.join(u' ').contains(u"{root}");
        if (needsRoot && spec.root.empty()) { *why = QStringLiteral("the arguments use {root} but the manifest names no root"); return std::nullopt; }
        Command c;
        c.program = r.program[0] ? QString::fromLatin1(r.program) : file;
        for (const QString &a : args) c.args << expand(a, file, Std::q(spec.root));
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

ExternalResult ExternalInstaller::launch(const InstallerSpec &spec, const QString &file, const QString &sha256, qint64 size, const QString &os)
{
    ExternalResult res;
    qint64 actualSize = 0;
    if (sha256Of(file, &actualSize) != sha256.toLower() || actualSize != size) { res.error = QStringLiteral("the downloaded installer no longer matches the signed manifest; not running it"); return res; }
    QString why;
    if (spec.signer && !verifySigner(*spec.signer, file, os, &why)) { res.error = why; return res; }
#ifndef Q_OS_WIN
    QFile::setPermissions(file, QFile::permissions(file) | QFileDevice::ExeOwner);
#endif
    QStringList args;
    for (const std::string &a : spec.args) args << expand(Std::q(a), file, Std::q(spec.root));
    QProcess p;
    p.setProgram(file);
    p.setArguments(args);
    QProcessEnvironment env = cleanEnvironment(os);
    const QProcessEnvironment sys = QProcessEnvironment::systemEnvironment();
    for (const char *k : {"DISPLAY", "WAYLAND_DISPLAY", "XAUTHORITY", "XDG_RUNTIME_DIR", "DBUS_SESSION_BUS_ADDRESS"}) if (sys.contains(QLatin1String(k))) env.insert(QLatin1String(k), sys.value(QLatin1String(k)));
    p.setProcessEnvironment(env);
    p.setWorkingDirectory(QFileInfo(file).absolutePath());
    if (!p.startDetached()) { res.error = QStringLiteral("cannot start the installer: %1").arg(p.errorString()); return res; }
    res.ok = true;
    return res;
}

ExternalResult ExternalInstaller::run(const InstallerSpec &spec, const QString &file, const QString &sha256, qint64 size, const QString &os, const Host &host)
{
    ExternalResult res;
    qint64 actualSize = 0;
    if (sha256Of(file, &actualSize) != sha256.toLower() || actualSize != size) { res.error = QStringLiteral("the downloaded installer no longer matches the signed manifest; not running it"); return res; }
    QString why;
    if (spec.signer && !verifySigner(*spec.signer, file, os, &why)) { res.error = why; return res; }
    const auto cmd = command(spec, file, os, &why);
    if (!cmd) { res.error = why; return res; }
#ifndef Q_OS_WIN
    QFile::setPermissions(file, QFile::permissions(file) | QFileDevice::ExeOwner);   // the agent's private copy
#endif
    return execute(*cmd, spec, os, host);
}

ExternalResult ExternalInstaller::execute(const Command &cmd, const InstallerSpec &spec, const QString &os, const Host &host)
{
    ExternalResult res;
    QTemporaryDir work;   // the installer's working directory: not the cache, not the install location
    QProcess p;
    p.setProgram(cmd.program);
    p.setArguments(cmd.args);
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
    if (Std::has(spec.successCodes, res.exitCode)) { res.ok = true; return res; }
    if (Std::has(spec.rebootCodes, res.exitCode)) { res.ok = true; res.rebootRequired = true; return res; }
    const QString out = lastLines(tail, 400);
    res.error = QStringLiteral("the installer exited with code %1%2").arg(res.exitCode).arg(out.isEmpty() ? QString() : QStringLiteral(": ") + out);
    return res;
}

bool ExternalInstaller::uninstallUsesFile(const InstallerSpec &spec)
{
    if (!spec.uninstall) return false;
    return Std::q(spec.uninstall->program).contains(u"{file}") || Std::q(spec.uninstall->args).join(u' ').contains(u"{file}") || (spec.type == InstallerSpec::Type::Msi && spec.uninstall->args.empty());
}

std::optional<ExternalInstaller::Command> ExternalInstaller::uninstallCommand(const InstallerSpec &spec, const QString &file, const QString &os, QString *why)
{
    if (!spec.uninstall) { *why = QStringLiteral("the manifest gives no way to uninstall this installer"); return std::nullopt; }
    Command c;
    if (spec.type == InstallerSpec::Type::Msi) {
        if (os != u"windows") { *why = QStringLiteral("msi installers run on windows only"); return std::nullopt; }
        c.program = QStringLiteral("msiexec");
        c.args = spec.uninstall->args.empty() ? QStringList{"/x", "{file}", "/qn", "/norestart"} : Std::q(spec.uninstall->args);
    } else {
        c.program = Std::q(spec.uninstall->program);
        c.args = Std::q(spec.uninstall->args);
    }
    c.program = expand(c.program, file, Std::q(spec.root));
    for (QString &a : c.args) a = expand(a, file, Std::q(spec.root));
    const bool usesRoot = Std::q(spec.uninstall->program).contains(u"{root}") || Std::q(spec.uninstall->args).join(u' ').contains(u"{root}");
    if (usesRoot && spec.root.empty()) { *why = QStringLiteral("the uninstall uses {root} but the manifest names no root"); return std::nullopt; }
    if (spec.type != InstallerSpec::Type::Msi && !QDir::isAbsolutePath(c.program)) { *why = QStringLiteral("the uninstaller must be an absolute path, not looked up on PATH"); return std::nullopt; }
    return c;
}

ExternalResult ExternalInstaller::uninstall(const InstallerSpec &spec, const QString &file, const QString &sha256, qint64 size, const QString &os, const Host &host)
{
    ExternalResult res;
    QString why;
    if (uninstallUsesFile(spec)) {
        qint64 actualSize = 0;
        if (sha256Of(file, &actualSize) != sha256.toLower() || actualSize != size) { res.error = QStringLiteral("the installer kept for uninstalling is gone or changed; not running it"); return res; }
    }
    const auto cmd = uninstallCommand(spec, file, os, &why);
    if (!cmd) { res.error = why; return res; }
    return execute(*cmd, spec, os, host);
}

} // namespace updraft::agent
