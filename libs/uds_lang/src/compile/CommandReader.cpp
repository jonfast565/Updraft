#include "CommandReader.h"

#include "../Names.h"
#include "../Patterns.h"
#include "../PayloadFiles.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/uds/OpTable.h"
#include "updraft/uds/Strings.h"

#include <algorithm>
#include <set>
#include <utility>

namespace updraft::uds
{

void CommandReader::read(const Line& l, const Words& toks, const std::string& cmd, const std::string& lc)
{
    if (controlCommand(l, toks, cmd, lc))
    {
        return;
    }

    if (lc == "file")
    {
        fileCommand(l, toks);
        return;
    }

    if (OpTable::isControl(lc))
    {
        err(l, toks[0], T::fmt("'%1' is only allowed outside Section/Function", { cmd }));
        return;
    }

    command(l, toks, lc, true);
}

void CommandReader::check(const Line& l, const Words& toks, const std::string& lc)
{
    if (lc == "goto" || lc == "call" || lc == "return" || lc == "quit" || lc == "abort")
    {
        return;
    }

    if (lc == "file")
    {
        fileCommand(l, toks, true);
        return;
    }

    command(l, toks, lc, false);
}

int CommandReader::put(Instr i, const Line& l)
{
    if (!m_flow.live())
    {
        return -1;
    }

    if (++m_count > kMaxInstructions)
    {
        err(l, T::fmt("script compiles to more than %1 instructions", { T::num(kMaxInstructions) }));
        m_unit.stop = true;
        return -1;
    }

    return m_block.add(std::move(i), l);
}

bool CommandReader::controlCommand(const Line& l, const Words& toks, const std::string& cmd, const std::string& lc)
{
    if (lc == "goto")
    {
        if (toks.size() != 2)
        {
            err(l, "Goto expects one label");
            return true;
        }

        const int idx = put(CodeBlock::instr("__jmp"), l);
        if (idx >= 0)
        {
            m_block.wait({ idx, -1, toks[1].text, l.line, l.file, toks[1].col + l.colOffset });
        }
    }
    else if (lc == "call")
    {
        if (toks.size() != 2)
        {
            err(l, "Call expects one function name");
            return true;
        }

        const int functionIndex = m_prog.functionIndex(toks[1].text);

        if (functionIndex < 0)
        {
            err(l, toks[1], T::fmt("undefined function '%1'", { toks[1].text }));
            return true;
        }

        put(CodeBlock::instr("Call", functionIndex), l);
    }
    else if (lc == "return" || lc == "quit")
    {
        if (toks.size() != 1)
        {
            err(l, T::fmt("%1 takes no arguments", { cmd }));
            return true;
        }

        put(CodeBlock::instr(lc == "return" ? "Return" : "Quit"), l);
    }
    else if (lc == "abort")
    {
        if (toks.size() > 2)
        {
            err(l, "Abort takes at most one message");
            return true;
        }

        Instr currentInstr = CodeBlock::instr("Abort");

        if (toks.size() == 2 && checkString(l, toks[1], toks[1].text))
        {
            currentInstr.args.push_back(toks[1].text);
        }

        put(currentInstr, l);
    }
    else
    {
        return false;
    }

    return true;
}

CommandReader::Parsed CommandReader::splitArgs(const Line& l, const Words& t, const OpSpec& spec)
{
    Parsed parsed;

    for (std::size_t i = 1; parsed.ok && i < t.size(); ++i)
    {
        if (!takeFlag(l, t, spec, &i, &parsed))
        {
            parsed.pos.push_back(t[i]);
        }
    }

    return parsed;
}

bool CommandReader::takeFlag(const Line& l, const Words& t, const OpSpec& spec, std::size_t* i, Parsed* parsed)
{
    const Word& word = t[*i];
    std::string name;
    std::optional<std::string> value;

    if (word.startsQuoted || !flagWord(word.text, &name, &value))
    {
        return false;
    }

    if (name == "nofail")
    {
        parsed->nofail = true;
        return true;
    }

    const auto found = spec.flags.find(name);

    if (found == spec.flags.end())
    {
        return false;
    }

    if (value)
    {
        parsed->flags[name].push_back(*value);
    }
    else if (found->second != 1)
    {
        parsed->flags[name].push_back("1");
    }
    else if (*i + 1 >= t.size())
    {
        err(l, word, T::fmt("flag /%1 needs a value", { name }));
        parsed->ok = false;
    }
    else
    {
        parsed->flags[name].push_back(t[++*i].text);
    }

    return true;
}

bool CommandReader::flagWord(const std::string& s, std::string* name, std::optional<std::string>* value)
{
    if (s.size() < 2 || s[0] != '/' || !T::asciiLetter(s[1]))
    {
        return false;
    }

    std::size_t i = 2;

    while (i < s.size() && (T::asciiLetter(s[i]) || T::asciiDigit(s[i]) || s[i] == '_' || s[i] == '-'))
    {
        ++i;
    }

    if (i < s.size() && s[i] != '=')
    {
        return false;
    }

    *name = base::Text::lower(s.substr(1, i - 1));
    *value = i < s.size() ? std::optional<std::string>(s.substr(i + 1)) : std::nullopt;

    return true;
}

std::string CommandReader::arityText(const OpSpec& spec) const
{
    if (spec.maxArgs < 0)
    {
        return T::fmt("at least %1", { T::num(spec.minArgs) });
    }

    if (spec.minArgs == spec.maxArgs)
    {
        return T::num(spec.minArgs);
    }

    return T::fmt("%1-%2", { T::num(spec.minArgs), T::num(spec.maxArgs) });
}

void CommandReader::command(const Line& l, const Words& toks, const std::string& lc, bool liveCmd)
{
    const OpSpec* spec = OpTable::find(lc);

    if (!spec)
    {
        err(l, toks[0], T::fmt("unknown command '%1'", { toks[0].text }));
        return;
    }

    if (liveCmd && m_flow.live() && !spec->runsOn(m_unit.targetOs))
    {
        err(l, toks[0], T::fmt("'%1' is not supported on %2", { spec->name, m_unit.targetOs }));
        return;
    }

    const Parsed parsed = splitArgs(l, toks, *spec);

    if (!parsed.ok || !argumentsFit(l, toks[0], *spec, parsed))
    {
        return;
    }

    if (lc == "macapplication")
    {
        m_prog.minFormat = std::max(m_prog.minFormat, 5); // unknown to an older setup
    }

    Instr in;
    in.op = spec->name;
    in.nofail = parsed.nofail;
    in.flags = parsed.flags;
    bool ok = true;

    for (int i = 0; i < int(parsed.pos.size()); ++i)
    {
        ok = opArgument(l, *spec, i, parsed.pos[std::size_t(i)], &in) && ok;
    }

    ok = checkFlagValues(l, toks[0], parsed) && ok;

    if (spec->name == "MessageBox")
    {
        ok = validateMessageBox(l, toks[0], in) && ok;
    }

    if (!ok || !liveCmd || !m_flow.live())
    {
        return;
    }

    const int idx = put(in, l);

    if (idx < 0)
    {
        return;
    }

    for (int pos : spec->labels)
    {
        if (pos < int(in.args.size()) && !in.args[std::size_t(pos)].empty())
        {
            m_block.wait({ idx, pos, in.args[std::size_t(pos)], l.line, l.file, toks[0].col + l.colOffset });
        }
    }
}

bool CommandReader::argumentsFit(const Line& l, const Word& command, const OpSpec& spec, const Parsed& parsed)
{
    const int count = int(parsed.pos.size());
    if (count < spec.minArgs || (spec.maxArgs >= 0 && count > spec.maxArgs))
    {
        err(l, command, T::fmt("%1 expects %2 argument(s), got %3", { spec.name, arityText(spec), T::num(count) }));
        return false;
    }

    if (spec.requiresSD && !parsed.flags.count("sd"))
    {
        err(l, command, T::fmt("%1 requires /SD <default> (unattended installs cannot answer it)", { spec.name }));
        return false;
    }

    return true;
}

bool CommandReader::checkFlagValues(const Line& l, const Word& command, const Parsed& parsed)
{
    bool ok = true;

    for (const auto& [name, values] : parsed.flags)
    {
        for (const std::string& value : values)
        {
            ok = (value == "1" || checkString(l, command, value)) && ok;
        }
    }

    return ok;
}

bool CommandReader::opArgument(const Line& l, const OpSpec& spec, int i, const Word& t, Instr* in)
{
    if (spec.isOutVar(i))
    {
        if (!t.text.starts_with('$'))
        {
            err(l, t, T::fmt("argument %1 must be a variable (e.g. $0)", { T::num(i + 1) }));
            return false;
        }

        const std::string upper = T::upper(t.text.substr(1));

        if (!varKnown(upper))
        {
            err(l, t, T::fmt("undefined variable $%1", { upper }));
            return false;
        }

        if (Names::readOnly(upper))
        {
            err(l, t, T::fmt("$%1 is read-only", { upper }));
            return false;
        }

        in->args.push_back(upper);
        return true;
    }

    in->args.push_back(t.text); // a label is patched once the block closes
    return spec.isLabel(i) || checkString(l, t, t.text);
}

bool CommandReader::validateMessageBox(const Line& l, const Word& t, const Instr& in)
{
    static const std::set<std::string> ids = { "IDOK", "IDCANCEL", "IDYES", "IDNO", "IDRETRY", "IDABORT", "IDIGNORE" };

    bool ok = true;

    if (!Patterns::matches(
            "MB_(OK|OKCANCEL|YESNO|YESNOCANCEL|RETRYCANCEL|ABORTRETRYIGNORE)(\\|MB_ICON(INFORMATION|QUESTION|EXCLAMATION|STOP))?",
            T::upper(in.args[0])))
    {
        err(l, t, T::fmt("invalid MessageBox type '%1'", { in.args[0] }));
        ok = false;
    }

    const auto sdFlag = in.flags.find("sd");
    const std::string sd =
        T::upper(sdFlag == in.flags.end() || sdFlag->second.empty() ? std::string() : sdFlag->second[0]);
    if (!ids.count(sd))
    {
        err(l, t, T::fmt("invalid /SD value '%1'", { sd }));
        ok = false;
    }

    for (std::size_t i = 2; i < in.args.size(); i += 2)
    {
        if (!ids.count(T::upper(in.args[i])))
        {
            err(l, t, T::fmt("expected IDxxx, got '%1'", { in.args[i] }));
            ok = false;
        }

        if (i + 1 >= in.args.size())
        {
            err(l, t, T::fmt("%1 needs a label", { in.args[i] }));
            ok = false;
        }
    }

    return ok;
}

void CommandReader::fileCommand(const Line& l, const Words& toks, bool dead)
{
    const OpSpec* spec = OpTable::find("File");
    Parsed parsed = splitArgs(l, toks, *spec);

    if (!parsed.ok)
    {
        return;
    }

    if (parsed.pos.empty())
    {
        err(l, toks[0], "File needs at least one source");
        return;
    }

    PayloadFiles::Request req;
    req.recursive = parsed.flags.count("r") > 0;

    for (const Word& t : parsed.pos)
    {
        if (Strings::hasVariables(t.text))
        {
            err(l, t, "File sources must be literal paths (resolved at compile time)");
            return;
        }

        bool ok = false;
        const std::string rel = cleanRel(Strings::unescapeLiteral(t.text).value_or(t.text), &ok);

        if (!ok)
        {
            err(l, t, T::fmt("File source '%1' must be relative to the payload and stay inside it", { t.text }));
            return;
        }

        req.sources.push_back(rel);
    }

    if (const auto found = parsed.flags.find("x"); found != parsed.flags.end())
    {
        for (const std::string& e : found->second)
        {
            req.excludes.push_back(Strings::normalizePath(e));
        }
    }

    if (const auto found = parsed.flags.find("oname"); found != parsed.flags.end())
    {
        bool ok = false;

        req.oname = cleanRel(found->second.empty() ? std::string() : found->second[0], &ok);

        if (!ok)
        {
            err(l, toks[0], "/oname must be a relative path");
            return;
        }
    }

    if (dead || !m_flow.live())
    {
        return;
    }

    Instr in = CodeBlock::instr("File");
    in.nofail = parsed.nofail;
    in.args = req.sources;
    base::Json::Array entries;

    std::string text;
    if (!m_unit.payloadDir.empty() && !PayloadFiles::resolve(m_unit.payloadDir, req, &entries, &text))
    {
        err(l, toks[0], text);
        return;
    }

    in.data = base::Json(std::move(entries));
    put(in, l);
}

} // namespace updraft::uds
