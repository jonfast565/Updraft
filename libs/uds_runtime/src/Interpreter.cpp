#include "updraft/uds/Interpreter.h"

#include "Session.h"
#include "Prerequisites.h"
#include "updraft/uds/OpTable.h"

namespace updraft::uds {

using namespace internal;

QStringList Interpreter::missingImplementations(const OpRegistry *ops)
{
    const OpRegistry &reg = ops ? *ops : OpRegistry::shared();
    QStringList missing;
    for (const OpSpec &s : OpTable::all())
        if (!reg.find(s.name)) missing << QString::fromStdString(s.name);
    return missing;
}

QString Interpreter::defaultInstallDir(const Program &program, const RunOptions &opt, QString *err)
{
    Session s(program, opt, opt.mode.toStdString());
    std::string e;
    if (!s.machine.resolveInstDir(&e)) {
        if (err) *err = QString::fromStdString(e);
        return {};
    }
    return QString::fromStdString(s.machine.env.var("INSTDIR"));
}

// Options for a call that only reads: a dry run (a stray mutating op is skipped), nothing to undo, no fault
// injection, and headless so it never blocks on a dialog.
RunOptions Interpreter::readOnly(const RunOptions &options)
{
    RunOptions o = options;
    o.journalSink = nullptr;
    o.dryRun = true;
    o.host = nullptr;
    o.fault = {};
    return o;
}

QString Interpreter::checkPage(const Program &program, const RunOptions &options, const QString &function)
{
    const RunOptions o = readOnly(options);
    Session s(program, o, o.mode.toStdString());
    std::string err;
    if (!s.prepare(o, &err)) return QString::fromStdString(err);
    const std::string fn = function.toStdString();
    if (program.functionIndex(fn) < 0) return QString::fromStdString("undefined validate function '" + fn + "'");
    const Flow f = s.machine.runCallback(fn);
    if (f == Flow::Next) return {};
    return QString::fromStdString(s.machine.error.empty() ? "rejected by " + fn : s.machine.error);
}

QList<RequirementStatus> Interpreter::checkRequirements(const Program &program, const RunOptions &options, QString *err)
{
    const RunOptions o = readOnly(options);
    Session s(program, o, o.mode.toStdString());
    std::string e;
    if (!s.prepare(o, &e)) { if (err) *err = QString::fromStdString(e); return {}; }
    return evaluateRequirements(s.machine);
}

QString Interpreter::expandText(const Program &program, const RunOptions &options, const QString &text, QString *err)
{
    if (!text.contains(u'$')) return text;
    const RunOptions o = readOnly(options);
    Session s(program, o, o.mode.toStdString());
    std::string e;
    if (!s.prepare(o, &e)) { if (err) *err = QString::fromStdString(e); return text; }
    const auto v = s.machine.expand(text.toStdString(), &e);
    if (!v) { if (err) *err = QString::fromStdString(e); return text; }
    return QString::fromStdString(*v);
}

namespace {
std::string hostOsName()
{
#if defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#else
    return "linux";
#endif
}
} // namespace

RunResult Interpreter::run(const Program &program, const RunOptions &opt)
{
    if (!opt.allowForeignTarget) {
        const std::string os = program.os();
        if (!os.empty() && os != hostOsName()) {
            RunResult r;
            r.error = QString::fromStdString("script was compiled for '" + program.target + "' and cannot run on " + hostOsName());
            return r;
        }
    }

    return runSession(program, opt, opt.mode.toStdString(), ".onInstFailed", [&](Session &s) {
        Machine &m = s.machine;
        int est = 0;   // for progress
        for (const SectionIR &sec : program.sections) if (sectionSelected(sec, opt)) est += Machine::countOps(sec.code);
        for (const Function &f : program.functions) if (f.name.starts_with('.')) est += Machine::countOps(f.code);
        m.opEstimate = std::max(1, est);

        FlowChain c;
        c.step(ensureRequirements(m));   // nothing is installed when the machine cannot run the program
        c.step(m.runCallback(".onInit"));
        if (c.ok() && opt.mode == u"upgrade") c.step(m.runCallback(".onUpgrade"));
        if (c.ok() && opt.mode == u"downgrade") c.step(m.runCallback(".onDowngrade"));
        for (const SectionIR &sec : program.sections) {
            if (!c.ok()) break;
            if (!sectionSelected(sec, opt)) continue;
            m.detail("Section: " + sec.name);
            m.env.currentSection = sectionKey(sec);
            const Flow f = m.runCode(sec.code, 0);
            m.env.currentSection.clear();
            c.step(f == Flow::Return ? Flow::Next : f);
        }
        if (c.ok()) c.step(m.runCallback(".onInstSuccess"));
        return c.flow;
    });
}

} // namespace updraft::uds
