#include "Prerequisites.h"

#include "updraft/uds/Registry.h"

#include <QDeadlineTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QOperatingSystemVersion>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>
#include <QSysInfo>
#include <QVersionNumber>

namespace updraft::uds::internal {

namespace {

bool sandboxed(const Machine &m) { return !m.env.sys.sysRoot.isEmpty(); }
QString fakePath(const Machine &m) { return m.env.sys.sysRoot + QStringLiteral("/prereqs.json"); }

QJsonObject fake(const Machine &m)
{
    QFile f(fakePath(m));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

void saveFake(const Machine &m, const QJsonObject &o)
{
    QSaveFile f(fakePath(m));
    if (f.open(QIODevice::WriteOnly)) { f.write(QJsonDocument(o).toJson()); f.commit(); }
}

QString osLabel(const QString &os)
{
    return os == u"windows" ? QStringLiteral("Windows") : os == u"macos" ? QStringLiteral("macOS") : QStringLiteral("Linux");
}

QString firstVersion(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("(\\d+(?:\\.\\d+)+)"));
    const auto m = re.match(text);
    return m.hasMatch() ? m.captured(1) : QString();
}

bool atLeast(const QString &have, const QString &need)
{
    if (need.isEmpty()) return true;
    if (have.isEmpty()) return false;
    return QVersionNumber::fromString(have) >= QVersionNumber::fromString(need);
}

QString humanBytes(qint64 b)
{
    if (b >= 1000LL * 1000 * 1000) return QStringLiteral("%1 GB").arg(double(b) / 1e9, 0, 'f', 1);
    if (b >= 1000LL * 1000) return QStringLiteral("%1 MB").arg(double(b) / 1e6, 0, 'f', 0);
    return QStringLiteral("%1 KB").arg(double(b) / 1e3, 0, 'f', 0);
}

// The running OS's version, as `Requires os` compares it.
QString osVersion(const Machine &m)
{
    if (sandboxed(m)) {
        const QString v = fake(m).value(u"os").toObject().value(u"version").toString();
        if (!v.isEmpty()) return v;
    }
    const QOperatingSystemVersion cur = QOperatingSystemVersion::current();
    if (cur.type() == QOperatingSystemVersion::Windows || cur.type() == QOperatingSystemVersion::MacOS) {
        QStringList parts{QString::number(cur.majorVersion())};
        if (cur.minorVersion() >= 0) parts << QString::number(cur.minorVersion());
        if (cur.microVersion() >= 0) parts << QString::number(cur.microVersion());
        return parts.join(u'.');
    }
    return firstVersion(QSysInfo::kernelVersion());
}

// Output of a detection command ("" when it cannot run). Sandbox: prereqs.json "commands".
QString commandOutput(const Machine &m, const QString &cmd)
{
    if (sandboxed(m)) return fake(m).value(u"commands").toObject().value(cmd).toString();
    QStringList parts = QProcess::splitCommand(cmd);
    if (parts.isEmpty()) return {};
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(parts.takeFirst(), parts, QIODevice::ReadOnly);
    if (!p.waitForStarted(5000)) return {};
    if (!p.waitForFinished(15000)) { p.kill(); p.waitForFinished(1000); return {}; }
    return QString::fromUtf8(p.readAll().left(64 * 1024));
}

QString registryValue(const Machine &m, const QString &key, const QString &name)
{
    QString err;
    const auto reg = openRegistry(m.env.sys.sysRoot, &err);
    RegValue v;
    if (!reg || !reg->get(key, name, &v)) return {};
    return v.data;
}

// Installed version of a runtime ("" = none). Known names have built-in detection; others use /detect.
QString runtimeVersion(const Machine &m, const RequirementIR &r)
{
    const QString name = r.args.value(0), need = r.args.value(1);
    if (sandboxed(m)) {
        const QJsonValue v = fake(m).value(u"runtimes").toObject().value(name);
        if (v.isString()) return v.toString();
    }
    if (!r.detect.isEmpty()) return firstVersion(commandOutput(m, r.detect));
    if (name.startsWith(u"vcredist-")) {
        const QString arch = name.mid(9);
        const QString key = arch == u"x86" ? QStringLiteral("HKLM\\SOFTWARE\\WOW6432Node\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\x86")
                                           : QStringLiteral("HKLM\\SOFTWARE\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\") + arch;
        if (registryValue(m, key, QStringLiteral("Installed")) != u"1") return {};
        return firstVersion(registryValue(m, key, QStringLiteral("Version")));   // "v14.38.33130.00"
    }
    // .NET: `dotnet --list-runtimes` lines "Microsoft.WindowsDesktop.App 8.0.1 [path]". A newer major does not run an
    // app built for an older one, so take the newest of the same major as the required version.
    const QString family = name == u"dotnet-desktop" ? QStringLiteral("Microsoft.WindowsDesktop.App")
                           : name == u"aspnetcore"   ? QStringLiteral("Microsoft.AspNetCore.App")
                                                     : QStringLiteral("Microsoft.NETCore.App");
    QVersionNumber best;
    const int major = need.isEmpty() ? -1 : QVersionNumber::fromString(need).majorVersion();
    for (const QString &line : commandOutput(m, QStringLiteral("dotnet --list-runtimes")).split(u'\n')) {
        const QStringList w = line.simplified().split(u' ');
        if (w.size() < 2 || w[0] != family) continue;
        const QVersionNumber v = QVersionNumber::fromString(w[1]);
        if ((major < 0 || v.majorVersion() == major) && v > best) best = v;
    }
    return best.isNull() ? QString() : best.toString();
}

qint64 freeBytes(Machine &m, const QString &dir)
{
    if (sandboxed(m)) {
        const QJsonValue v = fake(m).value(u"free_bytes");
        if (v.isDouble()) return qint64(v.toDouble());
    }
    QString d = dir;
    while (!d.isEmpty() && !QFileInfo::exists(d)) {   // the install folder usually does not exist yet
        const QString up = QFileInfo(d).path();
        if (up == d) break;
        d = up;
    }
    const QStorageInfo s(d.isEmpty() ? QDir::rootPath() : d);
    return s.isValid() ? s.bytesAvailable() : -1;
}

RequirementStatus evaluate(Machine &m, const RequirementIR &r)
{
    RequirementStatus s;
    s.kind = r.kind;
    const QString os = m.env.os;
    if (r.kind == u"os") {
        QStringList wanted;
        const QString have = osVersion(m);
        for (const QString &alt : r.args) {
            const QString name = alt.section(u'>', 0, 0).toLower(), need = alt.contains(u">=") ? alt.section(u'=', 1) : QString();
            wanted << (need.isEmpty() ? osLabel(name) : QStringLiteral("%1 %2 or later").arg(osLabel(name), need));
            if (name == os && atLeast(have, need)) s.met = true;
        }
        s.what = wanted.join(QStringLiteral(" or "));
        s.found = QStringLiteral("%1 %2").arg(osLabel(os), have);
        if (!s.met) s.message = QStringLiteral("This program needs %1; this computer has %2.").arg(s.what, s.found);
    } else if (r.kind == u"diskspace") {
        const qint64 need = r.args.value(0).toLongLong();
        QString err;
        const auto dir = m.expand(r.dir, &err);
        const QString path = dir ? *dir : r.dir;
        const qint64 have = freeBytes(m, path);
        s.what = QStringLiteral("%1 free on %2").arg(humanBytes(need), QDir::toNativeSeparators(path));
        s.found = have < 0 ? QStringLiteral("unknown") : QStringLiteral("%1 free").arg(humanBytes(have));
        s.met = have < 0 || have >= need;   // unknown: do not block (the copy itself reports a full disk)
        if (!s.met) s.message = QStringLiteral("Not enough disk space: %1 needed on %2, %3 available.").arg(humanBytes(need), QDir::toNativeSeparators(path), humanBytes(have));
    } else if (r.kind == u"runtime") {
        const QString name = r.args.value(0), need = r.args.value(1);
        const QString have = runtimeVersion(m, r);
        s.what = need.isEmpty() ? name : QStringLiteral("%1 %2").arg(name, need);
        s.found = have.isEmpty() ? QStringLiteral("not found") : have;
        s.met = !have.isEmpty() && atLeast(have, need);
        s.willInstall = !s.met && !r.installer.isEmpty();
        if (!s.met) s.message = have.isEmpty() ? QStringLiteral("%1 is required but not installed.").arg(s.what)
                                               : QStringLiteral("%1 is required; %2 is installed.").arg(s.what, have);
    } else if (r.kind == u"command") {
        const QString name = r.args.value(0), need = r.args.value(1);
        const QString out = commandOutput(m, r.detect.isEmpty() ? name + QStringLiteral(" --version") : r.detect);
        const QString have = firstVersion(out);
        s.what = need.isEmpty() ? name : QStringLiteral("%1 %2 or later").arg(name, need);
        s.found = out.isEmpty() ? QStringLiteral("not found") : have.isEmpty() ? QStringLiteral("found") : have;
        s.met = !out.isEmpty() && (need.isEmpty() || atLeast(have, need));
        if (!s.met) s.message = out.isEmpty() ? QStringLiteral("The program '%1' is required but was not found.").arg(name)
                                              : QStringLiteral("%1 is required; %2 was found.").arg(s.what, have.isEmpty() ? QStringLiteral("an unknown version") : have);
    } else if (r.kind == u"check") {
        s.what = r.args.value(0);
        // read-only (the compiler enforces it); run in dry-run mode so even a stray op changes nothing
        const Flow f = m.runCallback(r.args.value(0));
        s.met = f == Flow::Next;
        s.found = s.met ? QStringLiteral("ok") : QStringLiteral("refused");
        if (!s.met) s.message = m.error.isEmpty() ? QStringLiteral("rejected by %1").arg(s.what) : m.error;
        m.error.clear();
    }
    return s;
}

// Runs a bundled prerequisite installer. Exit 0 = done; 3010/1641 = done, restart needed.
bool runInstaller(Machine &m, const RequirementIR &r, QString *err)
{
    const QString name = r.args.value(0);
    const QString payload = QDir::cleanPath(m.opt.payloadDir);
    const QString file = QDir::cleanPath(QDir(payload).filePath(r.installer));
    if (payload.isEmpty() || !file.startsWith(payload + u'/') || !QFileInfo(file).isFile()) {
        *err = QStringLiteral("the installer for %1 (%2) is not in the package").arg(name, r.installer);
        return false;
    }
    if (!m.env.record(QStringLiteral("Requires"), {name, r.installer}, {}, /*irreversible*/ true)) { *err = m.env.abortOutcome().error; return false; }
    int code = 0;
    if (sandboxed(m)) {
        // tests: nothing runs; prereqs.json says how it went, and a success makes the runtime "installed"
        QJsonObject f = fake(m);
        code = f.value(u"installer_exit").toObject().value(name).toInt(0);
        m.host.detail(QStringLiteral("[sandbox] would run %1 %2").arg(r.installer, r.installerArgs));
        if (code == 0 || code == 3010 || code == 1641) {
            QJsonObject rt = f.value(u"runtimes").toObject();
            rt.insert(name, r.args.value(1, QStringLiteral("1.0")));
            f.insert(QStringLiteral("runtimes"), rt);
            saveFake(m, f);
        }
    } else {
        QProcess p;
        p.setProgram(file);
        p.setArguments(QProcess::splitCommand(r.installerArgs));
        p.setStandardOutputFile(QProcess::nullDevice());
        p.setStandardErrorFile(QProcess::nullDevice());
        p.start(QIODevice::ReadOnly);
        if (!p.waitForStarted(30000)) { *err = QStringLiteral("cannot start the installer for %1: %2").arg(name, p.errorString()); return false; }
        QDeadlineTimer deadline(30 * 60 * 1000);
        while (!p.waitForFinished(200)) {
            if (m.host.cancelled()) { p.kill(); p.waitForFinished(2000); *err = QStringLiteral("cancelled"); return false; }
            if (deadline.hasExpired()) { p.kill(); p.waitForFinished(2000); *err = QStringLiteral("the installer for %1 did not finish in 30 minutes").arg(name); return false; }
            if (p.state() == QProcess::NotRunning) break;
        }
        if (p.exitStatus() != QProcess::NormalExit) { *err = QStringLiteral("the installer for %1 crashed").arg(name); return false; }
        code = p.exitCode();
    }
    m.env.done();
    if (code == 3010 || code == 1641) {
        m.vars.insert(QStringLiteral("REBOOT_REQUIRED"), QStringLiteral("1"));
        m.host.detail(QStringLiteral("%1 was installed; a restart is needed to finish").arg(name));
        return true;
    }
    if (code != 0) { *err = QStringLiteral("the installer for %1 failed (exit code %2)").arg(name).arg(code); return false; }
    return true;
}

} // namespace

QList<RequirementStatus> evaluateRequirements(Machine &m)
{
    QList<RequirementStatus> out;
    for (const RequirementIR &r : m.prog.requirements) out << evaluate(m, r);
    return out;
}

Flow ensureRequirements(Machine &m)
{
    if (m.prog.requirements.isEmpty()) return Flow::Next;
    QStringList missing;
    Instr at;
    for (const RequirementIR &r : m.prog.requirements) {
        RequirementStatus s = evaluate(m, r);
        at.file = r.file;
        at.line = r.line;
        if (s.met) { m.host.detail(QStringLiteral("Requirement: %1 (%2)").arg(s.what, s.found)); continue; }
        if (s.willInstall && !m.opt.dryRun) {
            m.host.detail(QStringLiteral("Installing prerequisite %1").arg(s.what));
            QString err;
            if (!runInstaller(m, r, &err)) { m.setError(at, err); return Flow::Fail; }
            s = evaluate(m, r);
            if (s.met) { m.host.detail(QStringLiteral("Requirement: %1 (%2)").arg(s.what, s.found)); continue; }
            s.message = QStringLiteral("%1 is still missing after running its installer.").arg(s.what);
        } else if (s.willInstall) {
            m.host.detail(QStringLiteral("[dry-run] would install prerequisite %1").arg(s.what));
            continue;
        }
        missing << s.message;
    }
    if (missing.isEmpty()) return Flow::Next;
    m.setError(at, missing.join(u' '));
    return Flow::Fail;
}

} // namespace updraft::uds::internal
