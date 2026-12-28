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

std::string Script::Call::flag(const char* name) const
{
    const auto it = flags.find(name);

    return it == flags.end() || it->second.empty() ? std::string() : it->second.front();
}

const std::map<std::string, Script::Spec>& Script::commands()
{
    static const std::map<std::string, Spec> all =
    {
        {
            "StrCpy",
            { &Script::strCpy, { 0 } }
        },
        {
            "StrCmp",
            { &Script::strCmp, { 2, 3 } }
        },
        {
            "IntOp",
            { &Script::intOp, { 0 } }
        },
        {
            "Sleep",
            { &Script::sleep, {} }
        },
        {
            "DetailPrint",
            { &Script::nothing, {} }
        },
        {
            "MessageBox",
            { &Script::messageBox, { 3, 5 } }
        },
        {
            "SetOutPath",
            { &Script::setOutPath, {} }
        },
        {
            "File",
            { &Script::file, {} }
        },
        {
            "Delete",
            { &Script::deleteFile, {} }
        },
        {
            "RMDir",
            { &Script::rmDir, {} }
        },
        {
            "Rename",
            { &Script::rename, {} }
        },
        {
            "CopyFiles",
            { &Script::copyFiles, {} }
        },
        {
            "CreateDirectory",
            { &Script::createDirectory, {} }
        },
        {
            "Chmod",
            { &Script::chmod, {} }
        },
        {
            "Symlink",
            { &Script::symlink, {} }
        },
        {
            "IfFileExists",
            { &Script::ifFileExists, { 1, 2 } }
        },
        {
            "FileWrite",
            { &Script::fileWrite, {} }
        },
        {
            "FileReplace",
            { &Script::fileReplace, {} }
        },
        {
            "WriteINIStr",
            { &Script::writeIni, {} }
        },
        {
            "ReadINIStr",
            { &Script::readIni, { 0 } }
        },
        {
            "DeleteINIStr",
            { &Script::deleteIni, {} }
        },
        {
            "JsonSet",
            { &Script::jsonSet, {} }
        },
        {
            "JsonGet",
            { &Script::jsonGet, { 0 } }
        },
        {
            "Exec",
            { &Script::exec, {}, 0 }
        },
        {
            "ExecWait",
            { &Script::execWait, { 1 }, 0 }
        },
        {
            "ReadEnvStr",
            { &Script::readEnv, { 0 } }
        },
        {
            "WriteRegStr",
            { &Script::writeText, {} }
        },
        {
            "WriteRegExpandStr",
            { &Script::writeExpand, {} }
        },
        {
            "WriteRegDWORD",
            { &Script::writeDword, {} }
        },
        {
            "WriteRegQWORD",
            { &Script::writeQword, {} }
        },
        {
            "ReadRegStr",
            { &Script::readReg, { 0 } }
        },
        {
            "DeleteRegValue",
            { &Script::deleteValue, {} }
        },
        {
            "DeleteRegKey",
            { &Script::deleteKey, {} }
        },
        {
            "CreateShortcut",
            { &Script::shortcut, {}, 2 }
        },
        {
            "AddUninstallEntry",
            { &Script::uninstallEntry, {}, 4 }
        },
        {
            "RebootRequired",
            { &Script::rebootRequired, {} }
        },
        {
            "CheckDiskSpace",
            { &Script::diskSpace, { 0 } }
        },
        {
            "OSVersion",
            { &Script::osVersion, { 0 } }
        },
        {
            "IsUserAdmin",
            { &Script::isAdmin, { 0 } }
        },
    };

    return all;
}

Script::Script(Ground& ground, Journal& journal, const PackageFile& package, Run run)
    : m_ground(ground),
      m_journal(journal),
      m_package(package),
      m_program(*package.program),
      m_work(run.work),
      m_seconds(run.seconds),
      m_progress(ground.host, package.bytes(), PackageFile::kUnpacked)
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
        set(n, {});
    }

    m_sections = std::move(run.sections);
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
        set(name, m_ground.script(folder));
        m_folderVars.push_back(name);
    }

    for (const std::string& v : m_program.vars)
    {
        set(v, {});
    }

    for (const auto& [name, texts] : m_program.langStrings)
    {
        set(name, m_program.langText(name, "en"));
    }

    for (int i = 0; i <= 9; ++i)
    {
        set(std::to_string(i), {});
        set("R" + std::to_string(i), {});
    }

    set("EXEDIR", m_ground.script(run.work));
    set("PREV_VERSION", run.previous);
    set("INSTALL_MODE", run.mode);
    set("NAME", m_program.name);
    set("VERSION", m_program.version);
    set("PRODUCT", m_program.product);

    for (const uds::PageIR& page : m_program.pages) // nobody is asked: what the page would show at first
    {
        for (const uds::FieldIR& f : page.fields)
        {
            std::string why;

            set(f.var, expand(f.def, &why).value_or(std::string()));
        }
    }
}

std::string Script::var(const std::string& name) const
{
    const auto it = m_vars.find(name);

    return it == m_vars.end() ? std::string() : it->second;
}

void Script::result(const std::string& name, const std::optional<std::string>& value)
{
    set(name, Text::sanitizeUtf8(value.value_or(std::string())));
    set("LASTERROR", value ? "0" : "1");
}

std::optional<std::string> Script::expand(const std::string& text, std::string* why, bool command) const
{
    const auto value = [this](const std::string& n) -> std::optional<std::string>
    {
        const auto it = m_vars.find(n);

        return it == m_vars.end() ? std::nullopt : std::optional<std::string>(it->second);
    };

    if (!command)
    {
        return Strings::interpolate(text, value, why);
    }

    auto line = Strings::interpolateCommand(text, value, why);

    if (!line || m_ground.host.paths().style() != Paths::Style::Windows)
    {
        return line;
    }

    if (*why = Strings::batchProblem(text, *line, value); !why->empty())
    {
        line.reset();
    }

    return line;
}

// Relative to $OUTDIR.
std::string Script::path(const std::string& given) const
{
    if (Ground::absolute(given))
    {
        return Ground::clean(given);
    }

    return Ground::clean((var("OUTDIR").empty() ? var("INSTDIR") : var("OUTDIR")) + "/" + given);
}

std::string Script::codeRefusal(const std::vector<Instr>& code) const
{
    static const std::set<std::string> control = { "__jmp", "__jf", "Call", "Return", "Abort", "Quit" };
    for (const Instr& i : code)
    {
        if (control.count(i.op) || i.nofail)
        {
            continue; // one that may fail is skipped when it runs
        }

        if (!commands().count(i.op))
        {
            return "Its script uses " + i.op + ", which this client does not have";
        }

        if (const std::string why = m_ground.computer.lacks(i.op); !why.empty())
        {
            return "Its script uses " + i.op + ": " + why;
        }
    }

    return {};
}

// Only an installer has somebody to choose optional parts; an update by the client has none.
bool Script::isLeftOut(const uds::SectionIR& section) const
{
    return section.optional && !section.required &&
           std::find(m_sections.begin(), m_sections.end(), section.id) == m_sections.end();
}

// What only a part needs that isn't installed doesn't matter.
bool Script::isOfLeftOutPart(const uds::RequirementIR& r) const
{
    for (const auto& section : m_program.sections)
    {
        if (!r.section.empty() && base::Text::equalsIgnoreCase(section.id, r.section))
        {
            return isLeftOut(section);
        }
    }

    return false;
}

std::string Script::requirementRefusal(const uds::RequirementIR& r) const
{
    static const std::set<std::string> known = { "os", "diskspace", "check" };

    return known.count(r.kind) ? std::string()
                               : "It asks for a " + r.kind + (r.args.empty() ? "" : " (" + r.args[0] + ")") +
                                     ", which this client cannot look for";
}

std::string Script::pageRefusal(const uds::PageIR& page)
{
    for (const auto& field : page.fields)
    {
        if (field.required && field.showIf.empty() && (field.kind == "check" ? field.def != "1" : field.def.empty()))
        {
            return "It needs an answer (" + field.label + "), and this client cannot ask";
        }
    }

    return {};
}

std::string Script::pathRefusal(const std::string& path) const
{
    for (const std::string& part : Text::split(path, '/'))
    {
        if (const std::string why = m_ground.impossible(part); !why.empty())
        {
            return "The name " + part + " " + why;
        }
    }

    return {};
}

std::string Script::refusal() const
{
    if (m_program.execLevel == "admin" && !m_ground.computer.administrator())
    {
        return "It needs an administrator";
    }

    if (m_program.activation.enabled())
    {
        return "It has to be activated, which this client cannot do";
    }

    for (const auto& requirement : m_program.requirements)
    {
        if (isOfLeftOutPart(requirement))
        {
            continue;
        }

        if (const std::string why = requirementRefusal(requirement); !why.empty())
        {
            return why;
        }
    }

    for (const auto& section : m_program.sections)
    {
        if (const std::string why = isLeftOut(section) ? "" : codeRefusal(section.code); !why.empty())
        {
            return why;
        }
    }

    for (const auto& function : m_program.functions)
    {
        if (const std::string why = codeRefusal(function.code); !why.empty())
        {
            return why;
        }
    }

    for (const auto& page : m_program.pages)
    {
        if (const std::string why = pageRefusal(page); !why.empty())
        {
            return why;
        }
    }

    for (const auto& [path, item] : m_package.items)
    {
        if (const std::string why = pathRefusal(path); !why.empty())
        {
            return why;
        }
    }

    return {};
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
    const std::string dir = m_into.empty() ? path(expand(r.dir, &why).value_or("$INSTDIR")) : m_into;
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

    const auto dir = expand(m_program.installDir, &m_why);

    if (!dir)
    {
        return fail();
    }

    if (dir->empty())
    {
        m_why = "Its script names no folder to install into";
        return fail();
    }

    set("INSTDIR", m_into.empty() ? Ground::clean(*dir) : m_into);
    set("OUTDIR", var("INSTDIR"));
    m_folderVars.push_back("INSTDIR");

    for (const auto& r : m_program.requirements)
    {
        if (isOfLeftOutPart(r))
        {
            continue;
        }

        if (m_why = requirement(r); !m_why.empty())
        {
            return fail();
        }
    }

    Flow flow = call(".onInit");

    if (flow == Flow::Next && var("INSTALL_MODE") == "upgrade")
    {
        flow = call(".onUpgrade");
    }

    if (flow == Flow::Next && var("INSTALL_MODE") == "downgrade")
    {
        flow = call(".onDowngrade");
    }

    for (const auto& s : m_program.sections)
    {
        if (flow != Flow::Next)
        {
            break;
        }

        if (isLeftOut(s))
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
                                           : expand(in.args[0], &why).value_or("Stopped by its script"));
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

    m_jump = -1;

    if (in.op != "Call")
    {
        const Flow flow = execute(in);
        *at = m_jump >= 0 ? m_jump : *at + 1;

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
    const auto spec = commands().find(in.op);
    const bool here = spec != commands().end() && m_ground.computer.lacks(in.op).empty();
    std::string why = here ? "" : "not on this system";

    Call call
    {
        {},
        {},
        in.data
    };

    for (std::size_t i = 0; here && i < in.args.size(); ++i)
    {
        const auto optional =
            spec->second.raw.count(int(i))
                ? std::optional<std::string>(in.args[i])
                : expand(in.args[i], &why, int(i) == spec->second.command && !in.flags.count("words"));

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
        why = (this->*spec->second.run)(call);
    }

    if (why.empty())
    {
        return Flow::Next;
    }

    if (!in.nofail)
    {
        return stopped(in, in.op + ": " + why);
    }

    set("LASTERROR", "1");
    return Flow::Next;
}

bool Script::addFlag(const std::string& name, const std::vector<std::string>& values, Call* call,
                     std::string* why) const
{
    for (const std::string& raw : values.empty() ? std::vector<std::string>{ "" } : values)
    {
        const auto expanded = expand(raw, why);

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

    const auto expanded = expand(c["a"].asString(), why);

    if (!expanded)
    {
        return std::nullopt;
    }

    if (kind == "pred" && name == "FileExists")
    {
        return m_ground.there(path(*expanded)) && !isFolder(path(*expanded));
    }

    if (kind == "pred" && name == "DirExists")
    {
        return isFolder(path(*expanded));
    }

    const auto other = kind == "cmp" ? expand(c["b"].asString(), why) : std::nullopt;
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
