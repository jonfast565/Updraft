// +--------------------------------------------------------------------------------------------------+
// | File:        Machine.h                                                                           |
// | Description: The state of one script run as it executes: variables, install log, current error   |
// |              and step counts.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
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
        const SystemContext& context = opt.system;

        auto put = [&](const char* k, const std::string& v)
        {
            vars[k] = base::Fs::cleanPath(Strings::normalizePath(v));
        };

        put("TEMP", context.temp);
        put("HOME", context.home);
        put("PROGRAMFILES", context.programFiles);
        put("PROGRAMFILES64", context.programFiles64);
        put("APPDATA", context.appData);
        put("LOCALAPPDATA", context.localAppData);
        put("DESKTOP", context.desktop);

        // all users' Start Menu when the installer runs elevated (a per-user one would only show for the admin account)
        put("SMPROGRAMS", prog.execLevel == "admin" && !context.commonStartMenuPrograms.empty()
                              ? context.commonStartMenuPrograms
                              : context.startMenuPrograms);
        put("PROGRAMDATA", context.programData);

        // the standard place for applications, by who installs: the same script works on every OS
        put("APPDIR",
            prog.execLevel == "admin" && !context.appDirAdmin.empty() ? context.appDirAdmin : context.appDirUser);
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
            const auto expanded = expand(prog.installDir, err);

            if (!expanded)
            {
                return false;
            }

            dir = *expanded;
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
            const std::string upperUnicode = base::Text::upperUnicode(key);

            if (std::find(prog.vars.begin(), prog.vars.end(), upperUnicode) == prog.vars.end())
            {
                continue;
            }

            const auto expanded = expand(value, err);

            if (!expanded)
            {
                return false;
            }

            vars[upperUnicode] = *expanded;
            answers.insert(upperUnicode);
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

        auto interpolateCommand =
            command ? Strings::interpolateCommand(s, lookup, &why) : Strings::interpolate(s, lookup, &why);

        if (interpolateCommand && command && env.os == "windows" &&
            !(why = Strings::batchProblem(s, *interpolateCommand, lookup)).empty())
        {
            interpolateCommand.reset();
        }

        if (!interpolateCommand && err)
        {
            *err = why;
        }

        return interpolateCommand;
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

        const std::string path = env.path(value);

        const auto below = [&](const std::string& folder)
        {
            return !folder.empty() && folder != "/" && path.starts_with(folder + "/");
        };

        if (env.insideInstDir(path) || below(vars["TEMP"]))
        {
            return {};
        }

        for (const InstallLogEntry& e : log)
        {
            if (e.target == path)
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

        return "refusing " + path + ": the path comes from an answer and leads outside the program's own folders";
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

        if (const auto interpolate = Strings::interpolate(raw, lookup, nullptr))
        {
            out = interpolate->substr(0, interpolate->find('\n'));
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

    std::optional<bool> eval(const base::Json& condition, std::string* err)
    {
        const std::string& kind = condition["k"].asString();

        if (kind == "const")
        {
            return condition["v"].asBool();
        }

        if (kind == "not")
        {
            const auto holds = eval(condition["c"], err);

            return holds ? std::optional<bool>(!*holds) : std::nullopt;
        }

        if (kind == "and" || kind == "or")
        {
            return evalAll(condition["c"].array(), kind == "and", err);
        }

        if (kind == "pred")
        {
            return evalPredicate(condition, err);
        }

        if (kind == "cmp")
        {
            return evalComparison(condition, err);
        }

        *err = "unknown condition kind '" + kind + "'";

        return std::nullopt;
    }

    TraceEvent traceBase(const Instr& in, const std::string& kind) const
    {
        TraceEvent event;
        event.file = sourceName(in.file);
        event.line = in.line;
        event.kind = kind;
        event.op = in.op;

        return event;
    }

    void traceOp(const Instr& in, const std::vector<std::string>& args, const OpOutcome& o, const Vars& before,
                 int rowsBefore)
    {
        TraceEvent event = traceBase(in, "op");
        event.args = args;
        event.ok = o.ok;
        event.error = o.error;
        event.journalRowsBefore = rowsBefore;
        event.journalRowsAfter = env.rows;

        for (const auto& [k, v] : vars)
        {
            const auto found = before.find(k);
            if ((found == before.end() ? std::string() : found->second) != v)
            {
                event.changed.emplace_back(k, v);
            }
        }

        if (!o.ok && !in.nofail)
        {
            event.vars.insert(vars.begin(), vars.end());
        }

        host.trace(event);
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

        OpArgs args;
        args.data = in.data;

        if (!expandFlags(in, *spec, &args) || !expandArgs(in, *spec, &args))
        {
            return Flow::Fail;
        }

        const int idx = opCounter++;

        env.opIndex = idx;
        progress(idx, std::max(opEstimate, idx + 1), in.op + (args.a.empty() ? std::string() : ' ' + args.a.front()));

        if (opt.dryRun && spec->mutating)
        {
            showDryRun(in, args);
            return Flow::Next;
        }

        if (opt.fault.crashAtOp == idx && opt.fault.crashBeforeExecute && !spec->mutating)
        {
            return Flow::Crash;
        }

        const OpOutcome outcome = perform(in, *spec, *impl, args);

        // "crash before execute" on an op that never reached its journal write (nothing to do) still counts
        if (outcome.crash || (opt.fault.crashAtOp == idx && opt.fault.crashBeforeExecute))
        {
            return Flow::Crash;
        }

        const Flow flow = settle(in, args, outcome);

        return flow == Flow::Next ? injectedFault(in, idx) : flow;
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

            const Flow flow = runOne(code[pc], depth, &pc);
            if (flow != Flow::Next)
            {
                return flow;
            }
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

        const Flow flow = runCode(prog.functions[i].code, 0);

        return flow == Flow::Return ? Flow::Next : flow;
    }

    // "<file>:<line>: <op> failed (ignored): <why>", with the rescans of Qt's chained .arg() calls (the op name has no
    // '%', so replacing it and then the reason one at a time is the same as Qt's two-argument call).
    std::string ignoredFailure(const Instr& in, const std::string& why) const
    {
        using base::Text;
        std::string qtArg = Text::qtArg("%1:%2: %3 failed (ignored): %4", sourceName(in.file));
        qtArg = Text::qtArg(qtArg, std::to_string(in.line));

        return Text::qtArg(Text::qtArg(qtArg, in.op), why);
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

private:
    // "and" / "or": the first condition that decides ends it.
    std::optional<bool> evalAll(const base::Json::Array& conditions, bool isAnd, std::string* err)
    {
        for (const base::Json& condition : conditions)
        {
            const auto holds = eval(condition, err);

            if (!holds)
            {
                return std::nullopt;
            }

            if (*holds != isAnd)
            {
                return *holds; // short circuit
            }
        }

        return isAnd;
    }

    std::optional<bool> evalPredicate(const base::Json& condition, std::string* err)
    {
        const std::string& name = condition["n"].asString();

        if (name == "Silent")
        {
            return opt.silent;
        }

        const auto expanded = expand(condition["a"].asString(), err);

        if (!expanded)
        {
            return std::nullopt;
        }

        const std::string path = env.path(*expanded);

        if (name == "FileExists")
        {
            return Files::isFile(path) || Files::isLink(path);
        }

        if (name == "DirExists")
        {
            return Files::isDir(path);
        }

        *err = "unknown predicate " + name;

        return std::nullopt;
    }

    std::optional<bool> evalComparison(const base::Json& condition, std::string* err)
    {
        const auto left = expand(condition["a"].asString(), err);
        const auto right = left ? expand(condition["b"].asString(), err) : std::nullopt;

        if (!left || !right)
        {
            return std::nullopt;
        }

        const std::string& op = condition["op"].asString();

        if (!op.starts_with('V'))
        {
            return Strings::compareValues(op, *left, *right);
        }

        const auto order = Strings::compareVersions(op, *left, *right);

        if (!order)
        {
            warnings.push_back("version comparison with a non-version value ('" + *left + "' " + op + " '" + *right +
                               "') is false");
        }

        return order.value_or(false);
    }

    // The texts with their variables filled in; nothing, and the error set, when one of them can't be.
    std::optional<std::vector<std::string>> expandValues(const Instr& in, const std::vector<std::string>& raws,
                                                         bool command)
    {
        std::vector<std::string> values;

        for (const std::string& raw : raws)
        {
            std::string err;
            const auto expanded = expand(raw, &err, command);

            if (!expanded)
            {
                setError(in, err);
                return std::nullopt;
            }

            values.push_back(*expanded);
        }

        return values;
    }

    // flag values are script text like arguments (/icon "$INSTDIR/app.ico", /modify "... $INSTDIR")
    bool expandFlags(const Instr& in, const OpSpec& spec, OpArgs* args)
    {
        for (const auto& [name, raws] : in.flags)
        {
            const auto values = expandValues(in, raws, spec.isCommand(name));

            if (!values)
            {
                return false;
            }

            args->flags[name] = *values;
        }

        return true;
    }

    bool expandArgs(const Instr& in, const OpSpec& spec, OpArgs* args)
    {
        for (int i = 0; i < int(in.args.size()); ++i)
        {
            const std::string& raw = in.args[std::size_t(i)];

            if (spec.isOutVar(i) || spec.isLabel(i))
            {
                args->a.push_back(raw);
                continue;
            }

            std::string err;

            // on a Mac a file type is given an application's path, not a command
            const bool command = spec.isCommand(i) && !in.flags.contains("words") &&
                                 !(in.op == "RegisterFileAssoc" && env.os == "macos");
            const auto expanded = expand(raw, &err, command);

            if (expanded)
            {
                err = answerProblem(in.op, raw, *expanded);
            }

            if (!expanded || !err.empty())
            {
                setError(in, err);
                return false;
            }

            args->a.push_back(*expanded);
        }

        return true;
    }

    void showDryRun(const Instr& in, const OpArgs& args)
    {
        if (host.wantsTrace())
        {
            TraceEvent event = traceBase(in, "op");
            event.args = args.a;
            event.dryRun = true;

            host.trace(event);
        }

        detail("[dry-run] " + in.op + ' ' + base::Text::join(args.a, " "));

        if (in.op == "SetOutPath")
        {
            vars["OUTDIR"] = env.path(args.a[0]); // relative paths keep resolving
        }
    }

    // Runs the operation itself, and keeps what it learned, changed and had to say.
    OpOutcome perform(const Instr& in, const OpSpec& spec, const OpImpl& impl, const OpArgs& args)
    {
        const bool tracing = host.wantsTrace();
        Vars before;
        const int rowsBefore = env.rows;

        if (tracing)
        {
            before = vars;
        }

        const OpOutcome outcome = impl(env, args);

        learn(in, spec);

        if (tracing)
        {
            traceOp(in, args.a, outcome, before, rowsBefore);
        }

        warnings.insert(warnings.end(), env.warnings.begin(), env.warnings.end()); // what the operation had to say
        env.warnings.clear();
        return outcome;
    }

    // A failure ends the run unless the script ignores it; a success may name the instruction to go on with.
    Flow settle(const Instr& in, const OpArgs& args, const OpOutcome& outcome)
    {
        if (!outcome.ok && !in.nofail)
        {
            setError(in, in.op + ": " + outcome.error);
            return Flow::Fail;
        }

        if (!outcome.ok)
        {
            warnings.push_back(ignoredFailure(in, outcome.error));
            vars["LASTERROR"] = "1";
            return Flow::Next;
        }

        std::int64_t target = 0;
        if (outcome.jump >= 0 && base::Text::toInt64(args.arg(std::size_t(outcome.jump)), &target) && target >= 0 &&
            target <= std::numeric_limits<int>::max())
        {
            jump = int(target);
        }

        return Flow::Next;
    }

    // What a test asked to go wrong after this operation.
    Flow injectedFault(const Instr& in, int idx)
    {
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

    // One instruction; *pc becomes the place of the next one.
    Flow runOne(const Instr& in, int depth, int* pc)
    {
        if (in.op == "__jmp")
        {
            *pc = in.target;

            return Flow::Next;
        }

        if (in.op == "__jf")
        {
            return branch(in, pc);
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
            const auto message = in.args.empty() ? std::nullopt : expand(in.args[0], nullptr);

            setError(in, message.value_or("aborted by script"));
            return Flow::Fail;
        }

        if (in.op == "Call")
        {
            const Flow flow = call(in, depth);

            *pc += flow == Flow::Next ? 1 : 0;
            return flow;
        }

        jump = -1;

        const Flow flow = executeOp(in);
        *pc = jump >= 0 ? jump : *pc + 1;

        return flow;
    }

    // `If`: goes on with the next instruction when the condition holds, else at the target.
    Flow branch(const Instr& in, int* pc)
    {
        std::string err;
        const auto holds = eval(in.data, &err);

        if (!holds)
        {
            setError(in, err);
            return Flow::Fail;
        }

        if (host.wantsTrace())
        {
            TraceEvent event = traceBase(in, "if");
            event.op = "If";
            event.ok = *holds;

            host.trace(event);
        }

        *pc = *holds ? *pc + 1 : in.target;

        return Flow::Next;
    }

    Flow call(const Instr& in, int depth)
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

        const Flow flow = runCode(prog.functions[in.target].code, depth + 1);

        return flow == Flow::Return ? Flow::Next : flow;
    }
};

} // namespace updraft::uds::internal
