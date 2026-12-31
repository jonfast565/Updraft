// The interpreter itself: which commands there are, variables, conditions and the order things run in.
#include "Script.h"

#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/base/VersionRange.h"
#include "updraft/uds/Strings.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Json;
using base::Text;
using uds::Instr;
using uds::Strings;

Script::Script(Ground& ground, Journal& journal, const PackageFile& package, Run run)
    : m_ground(ground),
      m_program(*package.program),
      m_state(ground),
      m_files(ground, journal, m_state, run.work, package.bytes()),
      m_registry(ground, journal, m_files),
      m_commands({ ground, journal, package, m_state, m_files, m_registry, run.work, run.seconds }),
      m_check(ground, package, m_commands, run.sections)
{
    setUp(std::move(run));
}

void Script::setUp(Run run)
{
    for (const char* n :
         {
             "LASTERROR", "INSTDIR", "OUTDIR", "ACTIVATION", "TEMP", "HOME", "PROGRAMFILES", "PROGRAMFILES64",
             "APPDATA", "LOCALAPPDATA", "DESKTOP", "SMPROGRAMS", "PROGRAMDATA", "APPDIR"
         })
    {
        m_state.set(n, {});
    }

    m_into = run.into.empty() ? std::string() : m_ground.script(run.into);

    auto places = m_ground.computer.places(m_program.execLevel == "admin");

    if (!run.applications.empty())
    {
        for (const char* n : { "APPDIR", "PROGRAMFILES", "PROGRAMFILES64" })
        {
            places[n] = Charset::fromUtf8(run.applications, m_ground.host.charset());
        }
    }

    for (const auto& [name, folder] : places)
    {
        m_state.setFolder(name, m_ground.script(folder));
    }

    for (const std::string& v : m_program.vars)
    {
        m_state.set(v, {});
    }

    for (const auto& [name, texts] : m_program.langStrings)
    {
        m_state.set(name, m_program.langText(name, "en"));
    }

    for (int i = 0; i <= 9; ++i)
    {
        m_state.set(std::to_string(i), {});
        m_state.set("R" + std::to_string(i), {});
    }

    m_state.set("EXEDIR", m_ground.script(run.work));
    m_state.set("PREV_VERSION", run.previous);
    m_state.set("INSTALL_MODE", run.mode);
    m_state.set("NAME", m_program.name);
    m_state.set("VERSION", m_program.version);
    m_state.set("PRODUCT", m_program.product);

    for (const uds::PageIR& page : m_program.pages) // nobody is asked: what the page would show at first
    {
        for (const uds::FieldIR& f : page.fields)
        {
            std::string why;

            m_state.set(f.var, m_state.expand(f.def, &why).value_or(std::string()));
        }
    }
}

std::string Script::systems(const uds::RequirementIR& r) const
{
    // "10.0" and "10.0.19041" alike: missing parts are 0
    const auto parts = [](const std::string& v)
    {
        std::vector<std::int64_t> out(4, 0);

        const auto all = Text::split(v, '.');
        for (std::size_t i = 0; i < all.size() && i < out.size(); ++i)
        {
            Text::toInt64(all[i], &out[i]);
        }

        return out;
    };

    const std::string have = m_ground.computer.systemVersion();
    std::vector<std::string> wanted;

    for (const std::string& alt : r.args)
    {
        const std::size_t at = alt.find(">=");
        const std::string need = at == std::string::npos ? std::string() : alt.substr(at + 2);
        if (Text::lower(alt.substr(0, at)) == m_program.os() && (need.empty() || parts(have) >= parts(need)))
        {
            return {};
        }

        wanted.push_back(alt);
    }

    return "It needs " + Text::join(wanted, " or ") + "; this is " + have;
}

std::string Script::space(const uds::RequirementIR& r)
{
    std::int64_t need = 0;
    std::string why;
    const std::string dir = m_into.empty() ? m_state.path(m_state.expand(r.dir, &why).value_or("$INSTDIR")) : m_into;
    const std::int64_t have = m_ground.computer.freeBytes(m_ground.native(dir));

    if (r.args.empty() || !Text::toInt64(r.args[0], &need) || have < 0 || have >= need)
    {
        return {}; // unknown: the copy itself will say
    }

    return "It needs " + Text::bytesSi(need) + " free, and there is " + Text::bytesSi(have);
}

std::string Script::requirement(const uds::RequirementIR& r)
{
    if (r.kind == "os")
    {
        return systems(r);
    }

    if (r.kind == "diskspace")
    {
        return space(r);
    }

    if (call(r.args.empty() ? std::string() : r.args[0]) == Flow::Next)
    {
        return {};
    }

    return m_why.empty() ? "Its own check refused this computer" : m_why;
}

bool Script::run(std::string* why)
{
    const auto fail = [&]
    {
        *why = m_why.empty() ? "Its script stopped" : m_why;

        return false;
    };

    const auto dir = m_state.expand(m_program.installDir, &m_why);

    if (!dir)
    {
        return fail();
    }

    if (dir->empty())
    {
        m_why = "Its script names no folder to install into";
        return fail();
    }

    m_state.set("INSTDIR", m_into.empty() ? Ground::clean(*dir) : m_into);
    m_state.set("OUTDIR", m_state.var("INSTDIR"));
    m_state.isFolderVar("INSTDIR");

    for (const auto& r : m_program.requirements)
    {
        if (m_check.isOfLeftOutPart(r))
        {
            continue;
        }

        if (m_why = requirement(r); !m_why.empty())
        {
            return fail();
        }
    }

    Flow flow = call(".onInit");

    if (flow == Flow::Next && m_state.var("INSTALL_MODE") == "upgrade")
    {
        flow = call(".onUpgrade");
    }

    if (flow == Flow::Next && m_state.var("INSTALL_MODE") == "downgrade")
    {
        flow = call(".onDowngrade");
    }

    for (const auto& s : m_program.sections)
    {
        if (flow != Flow::Next)
        {
            break;
        }

        if (m_check.isLeftOut(s))
        {
            continue;
        }

        flow = code(s.code, 0);

        if (flow == Flow::Return)
        {
            flow = Flow::Next;
        }
    }

    if (flow == Flow::Next)
    {
        flow = call(".onInstSuccess");
    }

    return flow != Flow::Fail || fail();
}

// A script that stops, or anything that can't be taken away, ends it, and the journal puts all of it back.
bool Script::takeAway(const std::string& dir, const std::set<Installed>& items, std::string* why)
{
    m_files.goes();
    m_state.set("INSTDIR", dir);
    m_state.set("OUTDIR", dir);
    m_state.isFolderVar("INSTDIR");

    Flow flow = call("un.onInit");

    if (flow == Flow::Next)
    {
        flow = call("un.onUninstall");
    }

    if (flow != Flow::Next)
    {
        *why = m_why.empty() ? "Its script stopped the removal" : m_why;

        return false;
    }

    std::vector<std::string> files;
    std::vector<std::string> folders;

    for (const Installed& i : items)
    {
        if (i.kind == "file" || i.kind == "link")
        {
            files.push_back(i.target);
        }
        else if (i.kind == "dir")
        {
            folders.push_back(i.target);
        }
        else if (!m_registry.takeAway(i.target, i.meta, why))
        {
            return false;
        }
    }

    if (!m_files.remove(files, why) || !m_files.removeFolders(folders, why))
    {
        return false;
    }

    if (call("un.onUninstSuccess") != Flow::Fail)
    {
        return true;
    }

    *why = m_why;

    return false;
}

Script::Flow Script::call(const std::string& function)
{
    const int i = m_program.functionIndex(function);

    if (i < 0)
    {
        return Flow::Next;
    }

    const Flow flow = code(m_program.functions[std::size_t(i)].code, 0);

    return flow == Flow::Return ? Flow::Next : flow;
}

Script::Flow Script::stopped(const Instr& in, const std::string& why)
{
    const std::string source = in.file < int(m_program.sources.size())
                                   ? Ground::nameOf(Ground::clean(m_program.sources[std::size_t(in.file)]))
                                   : std::string("script");

    m_why = why + " (" + source + ":" + std::to_string(in.line) + ")";
    return Flow::Fail;
}

Script::Flow Script::code(const std::vector<Instr>& code, int depth)
{
    for (int at = 0; at >= 0 && at < int(code.size());)
    {
        const Flow flow = step(code[std::size_t(at)], depth, &at);
        if (flow != Flow::Next)
        {
            return flow;
        }
    }

    return Flow::Next;
}

Script::Flow Script::step(const Instr& in, int depth, int* at)
{
    constexpr std::int64_t kMostSteps = 5'000'000;
    std::string why;

    if (++m_steps > kMostSteps)
    {
        return stopped(in, "The script never ends");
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
        return stopped(in, in.args.empty() ? "Stopped by its script"
                                           : m_state.expand(in.args[0], &why).value_or("Stopped by its script"));
    }

    if (in.op == "__jmp")
    {
        *at = in.target;

        return Flow::Next;
    }

    if (in.op == "__jf")
    {
        const auto yes = condition(in.data, &why);

        if (!yes)
        {
            return stopped(in, why);
        }

        *at = *yes ? *at + 1 : in.target;

        return Flow::Next;
    }

    if (in.op != "Call")
    {
        const Flow flow = execute(in);
        *at = m_state.takeJump().value_or(*at + 1);

        return flow;
    }

    if (depth >= 32)
    {
        return stopped(in, "Functions call each other without end");
    }

    const Flow flow = code(m_program.functions[std::size_t(in.target)].code, depth + 1);

    ++*at;
    return flow == Flow::Return ? Flow::Next : flow;
}

Script::Flow Script::execute(const Instr& in)
{
    const ScriptCommand* const spec = m_commands.find(in.op);
    const bool here = spec && m_ground.computer.lacks(in.op).empty();
    std::string why = here ? "" : "not on this system";

    ScriptCall call
    {
        {},
        {},
        in.data
    };

    for (std::size_t i = 0; here && i < in.args.size(); ++i)
    {
        const auto optional =
            spec->raw.count(int(i))
                ? std::optional<std::string>(in.args[i])
                : m_state.expand(in.args[i], &why, int(i) == spec->command && !in.flags.count("words"));

        if (!optional)
        {
            return stopped(in, why);
        }

        call.a.push_back(*optional);
    }

    for (const auto& [name, values] : in.flags)
    {
        if (!addFlag(name, values, &call, &why))
        {
            return stopped(in, why);
        }
    }

    if (here)
    {
        why = spec->run(call);
    }

    if (why.empty())
    {
        return Flow::Next;
    }

    if (!in.nofail)
    {
        return stopped(in, in.op + ": " + why);
    }

    m_state.set("LASTERROR", "1");
    return Flow::Next;
}

bool Script::addFlag(const std::string& name, const std::vector<std::string>& values, ScriptCall* call,
                     std::string* why) const
{
    for (const std::string& raw : values.empty() ? std::vector<std::string>{ "" } : values)
    {
        const auto expanded = m_state.expand(raw, why);

        if (!expanded)
        {
            return false;
        }

        call->flags[name].push_back(*expanded);
    }

    return true;
}

std::optional<bool> Script::condition(const Json& c, std::string* why) const
{
    const std::string& kind = c["k"].asString();

    if (kind == "const")
    {
        return c["v"].asBool();
    }

    if (kind == "not")
    {
        const auto holds = condition(c["c"], why);

        return holds ? std::optional<bool>(!*holds) : std::nullopt;
    }

    if (kind == "and" || kind == "or")
    {
        return conditions(c["c"], kind == "and", why);
    }

    const std::string& name = c["n"].asString();
    const std::string& op = c["op"].asString();

    if (kind == "pred" && name == "Silent")
    {
        return true;
    }

    const auto expanded = m_state.expand(c["a"].asString(), why);

    if (!expanded)
    {
        return std::nullopt;
    }

    if (kind == "pred" && name == "FileExists")
    {
        return m_ground.there(m_state.path(*expanded)) && !m_files.isFolder(m_state.path(*expanded));
    }

    if (kind == "pred" && name == "DirExists")
    {
        return m_files.isFolder(m_state.path(*expanded));
    }

    const auto other = kind == "cmp" ? m_state.expand(c["b"].asString(), why) : std::nullopt;
    if (other)
    {
        return !op.empty() && op[0] == 'V' ? Strings::compareVersions(op, *expanded, *other).value_or(false)
                                           : Strings::compareValues(op, *expanded, *other);
    }

    if (kind != "cmp")
    {
        *why = "unknown condition " + (name.empty() ? kind : name);
    }

    return std::nullopt;
}

// All of them, or one: the first that differs from `all` decides.
std::optional<bool> Script::conditions(const Json& list, bool all, std::string* why) const
{
    for (const Json& one : list.array())
    {
        const auto holds = condition(one, why);
        if (!holds || *holds != all)
        {
            return holds;
        }
    }

    return all;
}

} // namespace updraft::legacy
