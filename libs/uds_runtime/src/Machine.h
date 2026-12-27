// +--------------------------------------------------------------------------------------------------+
// | File:        Machine.h                                                                           |
// | Description: The state of one script run as it executes: variables, install log, current error   |
// |              and step counts.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Flow.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Host.h"
#include "updraft/uds/OpArgs.h"
#include "updraft/uds/OpEnv.h"
#include "updraft/uds/OpOutcome.h"
#include "updraft/uds/OpRegistry.h"
#include "updraft/uds/OpSpec.h"
#include "updraft/uds/OpTable.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/Strings.h"
#include "updraft/uds/TraceEvent.h"

#include <algorithm>
#include <limits>
#include <set>

// Internal: the execution engine behind Interpreter (not installed).
namespace updraft::uds::internal
{

inline bool isControlOp(std::string_view op)
{
    return op == "__jmp" || op == "__jf" || op == "Call" || op == "Return" || op == "Abort" || op == "Quit";
}

class Machine
{
public:
    Machine(const Program& p, const RunOptions& o, Host& h, Journal& j)
        : prog(p),
          opt(o),
          host(h),
          env(o, p, h, j, o.system, vars, log)
    {}

    const Program& prog;
    const RunOptions& opt;
    Host& host;
    Vars vars;
    InstallLog log;
    OpEnv env;

    // result bookkeeping
    std::string error;
    std::string errorFile;
    int errorLine = 0;
    int opCounter = 0;
    int opEstimate = 1;
    std::int64_t steps = 0;
    int jump = -1;
    std::vector<std::string> warnings;

    // The host, spoken to in std strings.
    void detail(const std::string& line) { host.detail(line); }

    void progress(int index, int count, const std::string& what) { host.progress(index, count, what); }

    void init(const std::string& mode)
    {
        const SystemContext& s = opt.system;
        auto put = [&](const char* k, const std::string& v)
        {
            vars[k] = base::Fs::cleanPath(Strings::normalizePath(v));
        };

        put("TEMP", s.temp);
        put("HOME", s.home);
        put("PROGRAMFILES", s.programFiles);
        put("PROGRAMFILES64", s.programFiles64);
        put("APPDATA", s.appData);
        put("LOCALAPPDATA", s.localAppData);
        put("DESKTOP", s.desktop);
        // all users' Start Menu when the installer runs elevated (a per-user one would only show for the admin account)
        put("SMPROGRAMS", prog.execLevel == "admin" && !s.commonStartMenuPrograms.empty() ? s.commonStartMenuPrograms
                                                                                          : s.startMenuPrograms);
        put("PROGRAMDATA", s.programData);
        // the standard place for applications, by who installs: the same script works on every OS
        put("APPDIR", prog.execLevel == "admin" && !s.appDirAdmin.empty() ? s.appDirAdmin : s.appDirUser);
        vars["EXEDIR"] = opt.exeDir;
        vars["PREV_VERSION"] = opt.prevVersion;
        vars["INSTALL_MODE"] = mode;
        vars["NAME"] = prog.name;
        vars["VERSION"] = prog.version;
        vars["PRODUCT"] = prog.product;
        vars["ACTIVATION"] = opt.activation;

        for (const char* k : { "LASTERROR", "INSTDIR", "OUTDIR" })
        {
            vars[k] = std::string();
        }

        for (const std::string& v : prog.vars)
        {
            vars[v] = std::string();
        }

        for (const auto& [name, texts] : prog.langStrings)
        {
            vars[name] = prog.langText(name, opt.language);
        }

        for (int i = 0; i <= 9; ++i)
        {
            vars[std::to_string(i)] = std::string();
            vars["R" + std::to_string(i)] = std::string();
        }

        env.os = prog.os();
        env.dry = opt.dryRun;
    }

    bool resolveInstDir(std::string* err)
    {
        std::string dir = opt.instDir;

        if (dir.empty())
        {
            const auto v = expand(prog.installDir, err);

            if (!v)
            {
                return false;
            }

            dir = *v;
        }

        if (dir.empty())
        {
            *err = "no installation directory (script has no InstallDir)";
            return false;
        }

        const std::string clean = base::Fs::cleanPath(Strings::normalizePath(dir));
        vars["INSTDIR"] = clean;
        vars["OUTDIR"] = clean;
        return true;
    }

    // Values collected before the run (custom wizard pages, --set NAME=VALUE) for variables the script declared.
    bool applyPresets(std::string* err)
    {
        // in key order (std::map's byte order is Qt's UTF-16 order for every key that upper-cases to a declared name)
        for (const auto& [key, value] : opt.presetVars)
        {
            const std::string k = base::Text::upperUnicode(key);

            if (std::find(prog.vars.begin(), prog.vars.end(), k) == prog.vars.end())
            {
                continue;
            }

            const auto v = expand(value, err);

            if (!v)
            {
                return false;
            }

            vars[k] = *v;
            answers.insert(k);
        }

        return true;
    }

    // Variables that hold something a person typed, or made from it. Such a value is one word of a command line and no
    // path to anything outside the program's own folders.
    std::set<std::string> answers;

    std::optional<std::string> expand(const std::string& s, std::string* err, bool command = false)
    {
        std::string why;
        const auto lookup = [this](const std::string& n) -> std::optional<std::string>
        {
            const auto it = vars.find(n);

            if (it == vars.end())
            {
                return std::nullopt;
            }

            return it->second;
        };

        auto r = command ? Strings::interpolateCommand(s, lookup, &why) : Strings::interpolate(s, lookup, &why);

        if (r && command && env.os == "windows" && !(why = Strings::batchProblem(s, *r, lookup)).empty())
        {
            r.reset();
        }

        if (!r && err)
        {
            *err = why;
        }

        return r;
    }

    template <class Each>
    static void eachVariable(const std::string& s, Each&& each)
    {
        const auto onVar = [&](const std::string& n)
        {
            each(n);
            return true;
        };

        Strings::validateInterpolation(s, onVar, nullptr);
    }

    bool fromAnswers(const std::string& raw) const
    {
        bool any = false;
        const auto each = [&](const std::string& n)
        {
            any = any || answers.contains(n);
        };

        eachVariable(raw, each);
        return any;
    }

    // What Delete, RMDir and Rename may touch when an answer is part of the path: the program's own folder, the
    // temporary one, what this run installed, and below the folder the script itself wrote in front of the answer.
    std::string answerProblem(const std::string& op, const std::string& raw, const std::string& value)
    {
        if ((op != "Delete" && op != "RMDir" && op != "Rename") || !fromAnswers(raw))
        {
            return {};
        }

        const std::string p = env.path(value);
        const auto below = [&](const std::string& folder)
        {
            return !folder.empty() && folder != "/" && p.starts_with(folder + "/");
        };

        if (env.insideInstDir(p) || below(vars["TEMP"]))
        {
            return {};
        }

        for (const InstallLogEntry& e : log)
        {
            if (e.target == p)
            {
                return {};
            }
        }

        const std::string own = beforeAnswer(raw);
        const std::size_t slash = own.rfind('/');
        if (slash != std::string::npos && slash > 0 && below(base::Fs::cleanPath(own.substr(0, slash))))
        {
            return {};
        }

        return "refusing " + p + ": the path comes from an answer and leads outside the program's own folders";
    }

    std::string beforeAnswer(const std::string& raw)
    {
        std::string out;
        bool stopped = false;
        // the value of each variable is taken as it comes; text after the first answer is left out
        const auto lookup = [&](const std::string& n) -> std::optional<std::string>
        {
            stopped = stopped || answers.contains(n);
            return stopped ? std::string("\n") : vars[n];
        };

        if (const auto r = Strings::interpolate(raw, lookup, nullptr))
        {
            out = r->substr(0, r->find('\n'));
        }

        return Strings::normalizePath(out);
    }

    // What an operation stored is an answer when an answer went into it.
    void learn(const Instr& in, const OpSpec& spec)
    {
        bool any = in.op == "ReadEnvStr";

        for (const std::string& raw : in.args)
        {
            any = any || (Strings::hasVariables(raw) && fromAnswers(raw));
        }

        for (const int i : spec.outVars)
        {
            if (i >= int(in.args.size()))
            {
                continue;
            }

            const std::string name = base::Text::upperUnicode(in.args[std::size_t(i)]);
            if (any)
            {
                answers.insert(name);
            }
            else
            {
                answers.erase(name);
            }
        }
    }

    void setError(const Instr& in, const std::string& msg)
    {
        error = msg;
        errorLine = in.line;
        errorFile = sourcePath(in.file);
    }

    // The script file an instruction came from: full path, and its file name.
    std::string sourcePath(int file) const
    {
        return file >= 0 && file < int(prog.sources.size()) ? prog.sources[std::size_t(file)] : std::string();
    }

    std::string sourceName(int file) const { return Files::fileName(sourcePath(file)); }

    std::optional<bool> eval(const base::Json& c, std::string* err)
    {
        const std::string& k = c["k"].asString();

        if (k == "const")
        {
            return c["v"].asBool();
        }

        if (k == "not")
        {
            const auto v = eval(c["c"], err);
            return v ? std::optional<bool>(!*v) : std::nullopt;
        }

        if (k == "and" || k == "or")
        {
            const bool isAnd = k == "and";

            for (const base::Json& t : c["c"].array())
            {
                const auto v = eval(t, err);

                if (!v)
                {
                    return std::nullopt;
                }

                if (*v != isAnd)
                {
                    return *v; // short circuit
                }
            }

            return isAnd;
        }

        if (k == "pred")
        {
            const std::string& n = c["n"].asString();

            if (n == "Silent")
            {
                return opt.silent;
            }

            const auto a = expand(c["a"].asString(), err);

            if (!a)
            {
                return std::nullopt;
            }

            const std::string p = env.path(*a);

            if (n == "FileExists")
            {
                return Files::isFile(p) || Files::isLink(p);
            }

            if (n == "DirExists")
            {
                return Files::isDir(p);
            }

            *err = "unknown predicate " + n;
            return std::nullopt;
        }

        if (k == "cmp")
        {
            const auto a = expand(c["a"].asString(), err);
            const auto b = a ? expand(c["b"].asString(), err) : std::nullopt;

            if (!a || !b)
            {
                return std::nullopt;
            }

            const std::string& op = c["op"].asString();

            if (op.starts_with('V'))
            {
                const auto r = Strings::compareVersions(op, *a, *b);

                if (!r)
                {
                    warnings.push_back("version comparison with a non-version value ('" + *a + "' " + op + " '" + *b +
                                       "') is false");
                }

                return r.value_or(false);
            }

            return Strings::compareValues(op, *a, *b);
        }

        *err = "unknown condition kind '" + k + "'";
        return std::nullopt;
    }

    TraceEvent traceBase(const Instr& in, const std::string& kind) const
    {
        TraceEvent e;
        e.file = sourceName(in.file);
        e.line = in.line;
        e.kind = kind;
        e.op = in.op;
        return e;
    }

    void traceOp(const Instr& in, const std::vector<std::string>& args, const OpOutcome& o, const Vars& before,
                 int rowsBefore)
    {
        TraceEvent e = traceBase(in, "op");
        e.args = args;
        e.ok = o.ok;
        e.error = o.error;
        e.journalRowsBefore = rowsBefore;
        e.journalRowsAfter = env.rows;

        for (const auto& [k, v] : vars)
        {
            const auto b = before.find(k);
            if ((b == before.end() ? std::string() : b->second) != v)
            {
                e.changed.emplace_back(k, v);
            }
        }

        if (!o.ok && !in.nofail)
        {
            e.vars.insert(vars.begin(), vars.end());
        }

        host.trace(e);
    }

    Flow executeOp(const Instr& in)
    {
        const std::string& op = in.op;
        const OpSpec* spec = OpTable::find(in.op);
        const OpImpl* impl = spec ? (opt.ops ? *opt.ops : OpRegistry::shared()).find(in.op) : nullptr;

        if (!spec || !impl)
        {
            setError(in, "unknown operation '" + op + "'");
            return Flow::Fail;
        }

        host.betweenOps();

        if (host.cancelled())
        {
            setError(in, "cancelled");
            return Flow::Cancel;
        }

        OpArgs a;
        a.data = in.data;

        // flag values are script text like arguments (/icon "$INSTDIR/app.ico", /modify "... $INSTDIR")
        for (const auto& [name, raws] : in.flags)
        {
            std::vector<std::string> vals;

            for (const std::string& raw : raws)
            {
                std::string err;
                const auto v = expand(raw, &err, spec->isCommand(name));

                if (!v)
                {
                    setError(in, err);
                    return Flow::Fail;
                }

                vals.push_back(*v);
            }

            a.flags[name] = vals;
        }

        for (int i = 0; i < int(in.args.size()); ++i)
        {
            const std::string& raw = in.args[std::size_t(i)];

            if (spec->isOutVar(i) || spec->isLabel(i))
            {
                a.a.push_back(raw);
                continue;
            }

            std::string err;
            // on a Mac a file type is given an application's path, not a command
            const bool command =
                spec->isCommand(i) && !in.flags.contains("words") && !(op == "RegisterFileAssoc" && env.os == "macos");
            const auto v = expand(raw, &err, command);

            if (v)
            {
                err = answerProblem(op, raw, *v);
            }

            if (!v || !err.empty())
            {
                setError(in, err);
                return Flow::Fail;
            }

            a.a.push_back(*v);
        }

        const int idx = opCounter++;
        env.opIndex = idx;
        progress(idx, std::max(opEstimate, idx + 1), in.op + (a.a.empty() ? std::string() : ' ' + a.a.front()));

        if (opt.dryRun && spec->mutating)
        {
            if (host.wantsTrace())
            {
                TraceEvent e = traceBase(in, "op");
                e.args = a.a;
                e.dryRun = true;
                host.trace(e);
            }

            detail("[dry-run] " + in.op + ' ' + base::Text::join(a.a, " "));

            if (in.op == "SetOutPath")
            {
                vars["OUTDIR"] = env.path(a.a[0]); // relative paths keep resolving
            }

            return Flow::Next;
        }

        if (opt.fault.crashAtOp == idx && opt.fault.crashBeforeExecute && !spec->mutating)
        {
            return Flow::Crash;
        }

        const bool tracing = host.wantsTrace();
        Vars before;
        const int rowsBefore = env.rows;

        if (tracing)
        {
            before = vars;
        }

        const OpOutcome o = (*impl)(env, a);
        learn(in, *spec);

        if (tracing)
        {
            traceOp(in, a.a, o, before, rowsBefore);
        }

        warnings.insert(warnings.end(), env.warnings.begin(), env.warnings.end()); // what the operation had to say
        env.warnings.clear();

        if (o.crash)
        {
            return Flow::Crash;
        }

        // "crash before execute" on an op that never reached its journal write (nothing to do) still counts
        if (opt.fault.crashAtOp == idx && opt.fault.crashBeforeExecute)
        {
            return Flow::Crash;
        }

        if (!o.ok)
        {
            if (!in.nofail)
            {
                setError(in, op + ": " + o.error);
                return Flow::Fail;
            }

            warnings.push_back(ignoredFailure(in, o.error));
            vars["LASTERROR"] = "1";
        }
        else if (o.jump >= 0)
        {
            std::int64_t t = 0;
            if (base::Text::toInt64(a.arg(std::size_t(o.jump)), &t) && t >= 0 && t <= std::numeric_limits<int>::max())
            {
                jump = int(t);
            }
        }

        if (opt.fault.crashAtOp == idx && !opt.fault.crashBeforeExecute)
        {
            return Flow::Crash;
        }

        if (opt.fault.failAtOp == idx)
        {
            setError(in, "injected failure after op " + std::to_string(idx));
            return Flow::Fail;
        }

        return Flow::Next;
    }

    Flow runCode(const std::vector<Instr>& code, int depth)
    {
        int pc = 0;
        while (pc >= 0 && pc < int(code.size()))
        {
            if (++steps > opt.maxSteps)
            {
                setError(code[pc], "script exceeded the step limit (infinite loop?)");
                return Flow::Fail;
            }

            const Instr& in = code[pc];

            if (in.op == "__jmp")
            {
                pc = in.target;
                continue;
            }

            if (in.op == "__jf")
            {
                std::string err;
                const auto b = eval(in.data, &err);

                if (!b)
                {
                    setError(in, err);
                    return Flow::Fail;
                }

                if (host.wantsTrace())
                {
                    TraceEvent e = traceBase(in, "if");
                    e.op = "If";
                    e.ok = *b;
                    host.trace(e);
                }

                pc = *b ? pc + 1 : in.target;
                continue;
            }

            if (in.op == "Return")
            {
                return Flow::Return;
            }

            if (in.op == "Quit")
            {
                return Flow::Quit;
            }

            if (in.op == "Abort")
            {
                std::string err;
                std::string msg = "aborted by script";

                if (!in.args.empty())
                {
                    const auto m = expand(in.args[0], &err);
                    if (m)
                    {
                        msg = *m;
                    }
                }

                setError(in, msg);
                return Flow::Fail;
            }

            if (in.op == "Call")
            {
                if (depth >= 64)
                {
                    setError(in, "call depth exceeded (recursion?)");
                    return Flow::Fail;
                }

                if (in.target < 0 || in.target >= int(prog.functions.size()))
                {
                    setError(in, "bad call target");
                    return Flow::Fail;
                }

                const Flow f = runCode(prog.functions[in.target].code, depth + 1);
                if (f != Flow::Next && f != Flow::Return)
                {
                    return f;
                }

                ++pc;
                continue;
            }

            jump = -1;

            const Flow f = executeOp(in);
            if (f != Flow::Next)
            {
                return f;
            }

            pc = jump >= 0 ? jump : pc + 1;
        }

        return Flow::Next;
    }

    Flow runCallback(const std::string& name)
    {
        const int i = prog.functionIndex(name);

        if (i < 0)
        {
            return Flow::Next;
        }

        const Flow f = runCode(prog.functions[i].code, 0);
        return f == Flow::Return ? Flow::Next : f;
    }

    // "<file>:<line>: <op> failed (ignored): <why>", with the rescans of Qt's chained .arg() calls (the op name has no
    // '%', so replacing it and then the reason one at a time is the same as Qt's two-argument call).
    std::string ignoredFailure(const Instr& in, const std::string& why) const
    {
        using base::Text;
        std::string s = Text::qtArg("%1:%2: %3 failed (ignored): %4", sourceName(in.file));
        s = Text::qtArg(s, std::to_string(in.line));
        return Text::qtArg(Text::qtArg(s, in.op), why);
    }

    static int countOps(const std::vector<Instr>& c)
    {
        int n = 0;

        for (const Instr& i : c)
        {
            if (!isControlOp(i.op))
            {
                ++n;
            }
        }

        return n;
    }
};

} // namespace updraft::uds::internal
