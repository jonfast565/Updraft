#include "Prerequisites.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Process.h"
#include "updraft/core/QtText.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/SystemProbe.h"

#include <QDir>
#include <QFileInfo>

namespace updraft::uds::internal {

namespace {

using base::Json;
using P = SystemProbe;

std::string s(const QString &v) { return v.toStdString(); }
QString q(const std::string &v) { return QtText::fromStd(v); }

// A requirement in the Qt types the checks still use.
struct Req {
    QString kind;
    QStringList args;
    QString dir, installer, installerArgs, detect;
    explicit Req(const RequirementIR &r) : kind(q(r.kind)), dir(q(r.dir)), installer(q(r.installer)), installerArgs(q(r.installerArgs)), detect(q(r.detect))
    {
        for (const std::string &a : r.args) args << q(a);
    }
};

bool sandboxed(const Machine &m) { return !m.env.sys.sysRoot.empty(); }
std::string fakePath(const Machine &m) { return m.env.sys.sysRoot + "/prereqs.json"; }

// The sandbox's prereqs.json; an empty object when it is missing or does not parse.
Json fake(const Machine &m)
{
    std::string raw, err;
    if (!Files::readFileLimited(fakePath(m), 1 << 20, &raw, &err)) return Json::Object{};
    auto doc = Json::parse(raw);
    return doc && doc->isObject() ? *doc : Json(Json::Object{});
}

void saveFake(const Machine &m, const Json &o) { base::Fs::writeFileAtomic(fakePath(m), o.dump(4) + "\n"); }

QString osLabel(const QString &os)
{
    return os == u"windows" ? QStringLiteral("Windows") : os == u"macos" ? QStringLiteral("macOS") : QStringLiteral("Linux");
}

// The running OS's version, as `Requires os` compares it.
std::string osVersion(const Machine &m)
{
    if (sandboxed(m)) {
        const Json f = fake(m);
        const std::string v = f["os"]["version"].asString();
        if (!v.empty()) return v;
    }
    return P::osVersion();
}

// Output of a detection command ("" when it cannot run). Sandbox: prereqs.json "commands".
std::string commandOutput(const Machine &m, const std::string &cmd)
{
    if (sandboxed(m)) return std::string(fake(m)["commands"][cmd].asString());
    return P::commandOutput(cmd);
}

std::string registryValue(const Machine &m, const std::string &key, const std::string &name)
{
    const auto reg = Registry::open(m.env.sys.sysRoot, nullptr);
    RegValue v;
    if (!reg || !reg->get(key, name, &v)) return {};
    return v.data;
}

// Installed version of a runtime ("" = none). Known names have built-in detection; others use /detect.
std::string runtimeVersion(const Machine &m, const Req &r)
{
    const std::string name = s(r.args.value(0)), need = s(r.args.value(1));
    if (sandboxed(m)) {
        const Json f = fake(m);
        const Json &v = f["runtimes"][name];
        if (v.isString()) return v.asString();
    }
    if (!r.detect.isEmpty()) return P::firstVersion(commandOutput(m, s(r.detect)));
    if (name.rfind("vcredist-", 0) == 0) {
        const std::string arch = name.substr(9);
        const std::string key = arch == "x86" ? "HKLM\\SOFTWARE\\WOW6432Node\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\x86"
                                              : "HKLM\\SOFTWARE\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\" + arch;
        if (registryValue(m, key, "Installed") != "1") return {};
        return P::firstVersion(registryValue(m, key, "Version"));   // "v14.38.33130.00"
    }
    // .NET: `dotnet --list-runtimes` lines "Microsoft.WindowsDesktop.App 8.0.1 [path]". A newer major does not run an
    // app built for an older one, so take the newest of the same major as the required version.
    const std::string family = name == "dotnet-desktop" ? "Microsoft.WindowsDesktop.App"
                               : name == "aspnetcore"   ? "Microsoft.AspNetCore.App"
                                                        : "Microsoft.NETCore.App";
    const P::Segments needV = P::segments(need);
    const int major = need.empty() ? -1 : needV.empty() ? 0 : int(needV[0]);
    return P::newestRuntime(commandOutput(m, "dotnet --list-runtimes"), family, major);
}

std::int64_t freeBytes(Machine &m, const std::string &dir)
{
    if (sandboxed(m)) {
        const Json f = fake(m);
        const Json &v = f["free_bytes"];
        if (v.isNumber()) return std::int64_t(v.asNumber());
    }
    return P::freeBytes(dir);
}

RequirementStatus evaluate(Machine &m, const RequirementIR &ir)
{
    const Req r(ir);
    RequirementStatus st;
    st.kind = r.kind;
    const QString os = QString::fromStdString(m.env.os);
    if (r.kind == u"os") {
        QStringList wanted;
        const QString have = q(osVersion(m));
        for (const QString &alt : r.args) {
            const QString name = alt.section(u'>', 0, 0).toLower(), need = alt.contains(u">=") ? alt.section(u'=', 1) : QString();
            wanted << (need.isEmpty() ? osLabel(name) : QStringLiteral("%1 %2 or later").arg(osLabel(name), need));
            if (name == os && P::atLeast(s(have), s(need))) st.met = true;
        }
        st.what = wanted.join(QStringLiteral(" or "));
        st.found = QStringLiteral("%1 %2").arg(osLabel(os), have);
        if (!st.met) st.message = QStringLiteral("This program needs %1; this computer has %2.").arg(st.what, st.found);
    } else if (r.kind == u"diskspace") {
        const qint64 need = r.args.value(0).toLongLong();
        QString err;
        const auto dir = m.expand(s(r.dir), &err);
        const QString path = dir ? q(*dir) : r.dir;
        const qint64 have = freeBytes(m, s(path));
        const QString shown = q(P::nativeSeparators(s(path)));
        st.what = QStringLiteral("%1 free on %2").arg(QtText::bytesSi(need), shown);
        st.found = have < 0 ? QStringLiteral("unknown") : QStringLiteral("%1 free").arg(QtText::bytesSi(have));
        st.met = have < 0 || have >= need;   // unknown: do not block (the copy itself reports a full disk)
        if (!st.met) st.message = QStringLiteral("Not enough disk space: %1 needed on %2, %3 available.").arg(QtText::bytesSi(need), shown, QtText::bytesSi(have));
    } else if (r.kind == u"runtime") {
        const QString name = r.args.value(0), need = r.args.value(1);
        const QString have = q(runtimeVersion(m, r));
        st.what = need.isEmpty() ? name : QStringLiteral("%1 %2").arg(name, need);
        st.found = have.isEmpty() ? QStringLiteral("not found") : have;
        st.met = !have.isEmpty() && P::atLeast(s(have), s(need));
        st.willInstall = !st.met && !r.installer.isEmpty();
        if (!st.met) st.message = have.isEmpty() ? QStringLiteral("%1 is required but not installed.").arg(st.what)
                                               : QStringLiteral("%1 is required; %2 is installed.").arg(st.what, have);
    } else if (r.kind == u"command") {
        const QString name = r.args.value(0), need = r.args.value(1);
        const QString out = q(commandOutput(m, s(r.detect.isEmpty() ? name + QStringLiteral(" --version") : r.detect)));
        const QString have = q(P::firstVersion(s(out)));
        st.what = need.isEmpty() ? name : QStringLiteral("%1 %2 or later").arg(name, need);
        st.found = out.isEmpty() ? QStringLiteral("not found") : have.isEmpty() ? QStringLiteral("found") : have;
        st.met = !out.isEmpty() && (need.isEmpty() || P::atLeast(s(have), s(need)));
        if (!st.met) st.message = out.isEmpty() ? QStringLiteral("The program '%1' is required but was not found.").arg(name)
                                              : QStringLiteral("%1 is required; %2 was found.").arg(st.what, have.isEmpty() ? QStringLiteral("an unknown version") : have);
    } else if (r.kind == u"check") {
        st.what = r.args.value(0);
        // read-only (the compiler enforces it); run in dry-run mode so even a stray op changes nothing
        const Flow f = m.runCallback(r.args.value(0));
        st.met = f == Flow::Next;
        st.found = st.met ? QStringLiteral("ok") : QStringLiteral("refused");
        if (!st.met) st.message = m.error.isEmpty() ? QStringLiteral("rejected by %1").arg(st.what) : m.error;
        m.error.clear();
    }
    return st;
}

// Runs a bundled prerequisite installer. Exit 0 = done; 3010/1641 = done, restart needed.
bool runInstaller(Machine &m, const RequirementIR &ir, QString *err)
{
    const Req r(ir);
    const QString name = r.args.value(0);
    const QString payload = QDir::cleanPath(m.opt.payloadDir);
    const QString file = QDir::cleanPath(QDir(payload).filePath(r.installer));
    if (payload.isEmpty() || !file.startsWith(payload + u'/') || !QFileInfo(file).isFile()) {
        *err = QStringLiteral("the installer for %1 (%2) is not in the package").arg(name, r.installer);
        return false;
    }
    if (!m.env.record("Requires", {s(name), s(r.installer)}, {}, /*irreversible*/ true)) { *err = QString::fromStdString(m.env.abortOutcome().error); return false; }
    int code = 0;
    if (sandboxed(m)) {
        // tests: nothing runs; prereqs.json says how it went, and a success makes the runtime "installed"
        Json f = fake(m);
        code = int(f["installer_exit"][s(name)].asNumber(0));
        m.host.detail(QStringLiteral("[sandbox] would run %1 %2").arg(r.installer, r.installerArgs));
        if (code == 0 || code == 3010 || code == 1641) {
            Json rt = f["runtimes"].isObject() ? f["runtimes"] : Json(Json::Object{});
            rt.set(s(name), s(r.args.value(1, QStringLiteral("1.0"))));
            f.set("runtimes", rt);
            saveFake(m, f);
        }
    } else {
        base::Process::Options o;
        o.discardOutput = true;
        o.timeoutMs = 30 * 60 * 1000;
        o.cancelled = [&m] { return m.host.cancelled(); };
        const auto run = base::Process::run(s(file), base::Process::splitCommand(s(r.installerArgs)), o);
        if (!run.started) { *err = QStringLiteral("cannot start the installer for %1: %2").arg(name, q(run.error)); return false; }
        if (run.cancelled) { *err = QStringLiteral("cancelled"); return false; }
        if (run.timedOut) { *err = QStringLiteral("the installer for %1 did not finish in 30 minutes").arg(name); return false; }
        if (run.crashed) { *err = QStringLiteral("the installer for %1 crashed").arg(name); return false; }
        code = run.exitCode;
    }
    m.env.done();
    if (code == 3010 || code == 1641) {
        m.vars["REBOOT_REQUIRED"] = "1";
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
    if (m.prog.requirements.empty()) return Flow::Next;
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
