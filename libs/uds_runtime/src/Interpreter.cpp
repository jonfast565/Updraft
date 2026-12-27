#include "updraft/uds/Interpreter.h"

#include "Session.h"
#include "Prerequisites.h"
#include "updraft/uds/OpTable.h"

namespace updraft::uds
{

using namespace internal;

std::vector<std::string> Interpreter::missingImplementations(const OpRegistry* ops)
{
    const OpRegistry& reg = ops ? *ops : OpRegistry::shared();
    std::vector<std::string> missing;

    for (const OpSpec& s : OpTable::all())
    {
        if (!reg.find(s.name))
        {
            missing.push_back(s.name);
        }
    }

    return missing;
}

std::string Interpreter::defaultInstallDir(const Program& program, const RunOptions& opt, std::string* err)
{
    Session s(program, opt, opt.mode);

    std::string e;
    if (!s.machine.resolveInstDir(&e))
    {
        if (err)
        {
            *err = e;
        }

        return {};
    }

    return s.machine.env.var("INSTDIR");
}

// Options for a call that only reads: a dry run (a stray mutating op is skipped), nothing to undo, no fault
// injection, and headless so it never blocks on a dialog.
RunOptions Interpreter::readOnly(const RunOptions& options)
{
    RunOptions o = options;
    o.journalSink = nullptr;
    o.dryRun = true;
    o.host = nullptr;
    o.fault = {};
    return o;
}

std::string Interpreter::checkPage(const Program& program, const RunOptions& options, const std::string& function)
{
    const RunOptions o = readOnly(options);
    Session s(program, o, o.mode);

    std::string err;
    if (!s.prepare(o, &err))
    {
        return err;
    }

    if (program.functionIndex(function) < 0)
    {
        return "undefined validate function '" + function + "'";
    }

    const Flow f = s.machine.runCallback(function);
    if (f == Flow::Next)
    {
        return {};
    }

    return s.machine.error.empty() ? "refused by " + function : s.machine.error;
}

std::vector<RequirementStatus> Interpreter::checkRequirements(const Program& program, const RunOptions& options,
                                                              std::string* err)
{
    const RunOptions o = readOnly(options);
    Session s(program, o, o.mode);

    std::string e;
    if (!s.prepare(o, &e))
    {
        if (err)
        {
            *err = e;
        }

        return {};
    }

    return evaluateRequirements(s.machine);
}

std::string Interpreter::expandText(const Program& program, const RunOptions& options, const std::string& text,
                                    std::string* err)
{
    if (text.find('$') == std::string::npos)
    {
        return text;
    }

    const RunOptions o = readOnly(options);
    Session s(program, o, o.mode);
    std::string e;

    if (!s.prepare(o, &e))
    {
        if (err)
        {
            *err = e;
        }

        return text;
    }

    const auto v = s.machine.expand(text, &e);

    if (!v)
    {
        if (err)
        {
            *err = e;
        }

        return text;
    }

    return *v;
}

namespace
{

std::string hostOsName()
{
#if defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#elif defined(__HAIKU__)
    return "haiku";
#else
    return "linux";
#endif
}

} // namespace

RunResult Interpreter::run(const Program& program, const RunOptions& opt)
{
    if (!opt.allowForeignTarget)
    {
        const std::string os = program.os();
        if (!os.empty() && os != hostOsName())
        {
            RunResult r;
            r.error = "script was compiled for '" + program.target + "' and cannot run on " + hostOsName();
            return r;
        }
    }

    return runSession(program, opt, opt.mode, ".onInstFailed",
                      [&](Session& s)
                      {
                          Machine& m = s.machine;
                          int est = 0; // for progress

                          for (const SectionIR& sec : program.sections)
                          {
                              if (sectionSelected(sec, opt))
                              {
                                  est += Machine::countOps(sec.code);
                              }
                          }

                          for (const Function& f : program.functions)
                          {
                              if (f.name.starts_with('.'))
                              {
                                  est += Machine::countOps(f.code);
                              }
                          }

                          m.opEstimate = std::max(1, est);

                          FlowChain c;
                          c.step(ensureRequirements(m)); // nothing is installed when the machine cannot run the program
                          c.step(m.runCallback(".onInit"));

                          if (c.ok() && opt.mode == "upgrade")
                          {
                              c.step(m.runCallback(".onUpgrade"));
                          }

                          if (c.ok() && opt.mode == "downgrade")
                          {
                              c.step(m.runCallback(".onDowngrade"));
                          }

                          for (const SectionIR& sec : program.sections)
                          {
                              if (!c.ok())
                              {
                                  break;
                              }

                              if (!sectionSelected(sec, opt))
                              {
                                  continue;
                              }

                              m.detail("Section: " + sec.name);
                              m.env.currentSection = sectionKey(sec);
                              const Flow f = m.runCode(sec.code, 0);
                              m.env.currentSection.clear();
                              c.step(f == Flow::Return ? Flow::Next : f);
                          }

                          if (c.ok())
                          {
                              c.step(m.runCallback(".onInstSuccess"));
                          }

                          return c.flow;
                      });
}

} // namespace updraft::uds
