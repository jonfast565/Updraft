#include "Processor.h"

#include "CondFrame.h"
#include "IncludePath.h"
#include "Macro.h"
#include "Str.h"
#include "updraft/base/Fs.h"
#include "updraft/uds/Lexer.h"

#include <set>

namespace updraft::uds
{

const std::set<Processor::U16>& Processor::reserved()
{
    static const std::set<U16> all =
    {
        u"If", u"ElseIf", u"Else", u"EndIf", u"While", u"EndWhile", u"ForEach", u"EndForEach", u"IsWindows", u"IsMacOS",
        u"IsLinux", u"IsHaiku", u"IsRiscOS", u"FileExists", u"DirExists", u"Silent"
    };

    return all;
}

void Processor::run(const std::string& name, std::string_view src)
{
    const int idx = addFile(name, -1, 0);

    processText(idx, decode(src), 0);

    if (!conds.empty())
    {
        error(idx, conds.back().line, 1, u"!if without matching !endif");
    }

    if (collecting)
    {
        error(macroFile, macroLine, 1, u"!macro '" + macroName + u"' without matching !macroend");
    }

    for (const auto& [k, v] : defines)
    {
        res.defines[Str::u8(k)] = Str::u8(v);
    }
}

Processor::U16 Processor::substitute(const U16& line, int file, int ln)
{
    U16 cur = line;

    for (int pass = 0; pass < 8; ++pass)
    {
        U16 out;
        const bool changed = substituteOnce(cur, &out);

        cur = std::move(out);

        if (!changed)
        {
            return cur;
        }
    }

    error(file, ln, 1, u"define substitution did not converge (recursive !define?)");
    return cur;
}

bool Processor::substituteOnce(const U16& line, U16* out) const
{
    bool changed = false;

    for (std::size_t i = 0; i < line.size(); ++i)
    {
        std::size_t end = 0;
        if (const U16* value = defineAt(line, i, &end))
        {
            *out += *value;
            i = end;
            changed = true;
            continue;
        }

        if (line[i] == u'$' && i + 1 < line.size() && line[i + 1] == u'$')
        {
            *out += line.substr(i, 2); // keep $$ intact
            ++i;
            continue;
        }

        *out += line[i];
    }

    return changed;
}

const Processor::U16* Processor::defineAt(const U16& line, std::size_t at, std::size_t* end) const
{
    if (line[at] != u'$' || at + 1 >= line.size() || line[at + 1] != u'{')
    {
        return nullptr;
    }

    *end = line.find(u'}', at + 2);

    if (*end == U16::npos)
    {
        return nullptr;
    }

    const U16 name = line.substr(at + 2, *end - at - 2);
    const auto define = defines.find(name);

    return reserved().contains(name) || define == defines.end() ? nullptr : &define->second;
}

void Processor::emitLine(const U16& text, int file, int line, int off)
{
    if (++totalLines > kMaxLines)
    {
        if (!aborted)
        {
            error(file, line, 1, "script expands to more than " + std::to_string(kMaxLines) + " lines");
        }

        aborted = true;
        return;
    }

    const U16 trimmed = Str::trimmed(text);
    if (!trimmed.empty())
    {
        res.lines.push_back({ Str::u8(trimmed), file, line, off });
    }
}

std::optional<std::string> Processor::loadInclude(const std::string& fromName, const U16& target16,
                                                  std::string* resolved, std::string* err)
{
    const std::string target = Str::u8(target16);

    if (opts.includeRoot.empty())
    {
        *err = "!include is not available here (no include root)";

        return std::nullopt;
    }

    const std::string path = base::Fs::cleanFromRoot(
        (IncludePath::isAbsolute(target) ? std::string() : base::Fs::folderOf(fromName) + "/") + target);
    const std::string root = base::Fs::cleanFromRoot(opts.includeRoot);

    if (opts.readFile)
    {
        if ((path + "/").rfind(root + "/", 0) != 0 && path.rfind(root + "/", 0) != 0)
        {
            *err = "include '" + target + "' is outside the include root";

            return std::nullopt;
        }

        *resolved = path;
        auto content = opts.readFile(path);

        if (!content)
        {
            *err = "cannot read include '" + target + "'";
        }

        return content;
    }

    const std::string canon = IncludePath::canonical(path);
    const std::string canonRoot = IncludePath::canonical(root);

    if (canon.empty())
    {
        *err = "cannot find include '" + target + "'";

        return std::nullopt;
    }

    if (canon.rfind(canonRoot + "/", 0) != 0)
    {
        *err = "include '" + target + "' is outside the include root";

        return std::nullopt;
    }

    auto data = base::Fs::readFile(canon, kMaxFileBytes);

    if (!data)
    {
        *err = "cannot read include '" + target + "' (missing or larger than 4 MiB)";

        return std::nullopt;
    }

    *resolved = canon;

    return data;
}

void Processor::processText(int file, const U16& text, int depth)
{
    const std::vector<U16> physical = Str::lines(text);
    bool inBlock = false;
    U16 pending;
    int pendingLine = 0;
    int pendingOff = 0;

    for (std::size_t i = 0; i < physical.size() && !aborted; ++i)
    {
        U16View raw = physical[i];

        if (!raw.empty() && raw.back() == u'\r')
        {
            raw.remove_suffix(1);
        }

        if (raw.size() > kMaxLineChars)
        {
            error(file, int(i) + 1, 1, "line longer than " + std::to_string(kMaxLineChars) + " characters");
            continue;
        }

        const U16 stripped = Lexer::stripComments16(raw, &inBlock);

        if (pending.empty())
        {
            pendingLine = int(i) + 1;
            pendingOff = indentOf(stripped);
        }

        if (Lexer::endsWithContinuation16(stripped))
        {
            U16 trimmed = Str::trimmed(stripped);

            trimmed.pop_back();
            pending += trimmed + u' ';
            continue;
        }

        const U16 logical = pending + stripped;

        pending.clear();
        handleLine(file, pendingLine, pendingOff, logical, depth);
    }

    if (!pending.empty())
    {
        handleLine(file, pendingLine, pendingOff, pending, depth);
    }

    if (inBlock)
    {
        error(file, int(physical.size()), 1, u"unterminated /* comment");
    }
}

int Processor::indentOf(const U16& line)
{
    int indent = 0;

    while (std::size_t(indent) < line.size() && Lexer::isSpace(line[std::size_t(indent)]))
    {
        ++indent;
    }

    return indent;
}

bool Processor::collect(const U16& t, int file, int ln)
{
    if (!collecting)
    {
        return false;
    }

    if (Str::startsWith(t, u"!macroend"))
    {
        macros[Str::lower(macroName)] = macroDef;
        collecting = false;
    }
    else if (Str::startsWith(t, u"!macro "))
    {
        error(file, ln, 1, u"nested !macro is not supported");
    }
    else
    {
        macroDef.body.push_back({ t, file, ln });
    }

    return true;
}

void Processor::handleLine(int file, int ln, int off, const U16& logical, int depth)
{
    const U16 trimmed = Str::trimmed(logical);

    if (trimmed.empty() || collect(trimmed, file, ln))
    {
        return;
    }

    const U16 first = Str::lower(Str::firstWord(trimmed));

    if (!active() && !isConditional(first))
    {
        return;
    }

    if (trimmed[0] != u'!')
    {
        emitLine(substitute(trimmed, file, ln), file, ln, off);
        return;
    }

    const bool literal = first == u"!ifdef" || first == u"!ifndef" || first == u"!undef" || first == u"!macro" ||
                         first == u"!else" || first == u"!endif";
    std::string tokErr;
    const std::vector<Lexer::Token16> toks =
        Lexer::tokenize16(literal ? trimmed : substitute(trimmed, file, ln), &tokErr);

    if (!tokErr.empty())
    {
        error(file, ln, 1, tokErr);
        return;
    }

    directive(file, ln, off, toks, depth);
}

void Processor::directive(int file, int ln, int off, const Toks& toks, int depth)
{
    const U16 cmd = Str::lower(toks[0].text);

    if (cmd == u"!define")
    {
        return define(file, ln, toks);
    }

    if (cmd == u"!undef")
    {
        defines.erase(arg(toks, 1));
        return;
    }

    if (cmd == u"!ifdef" || cmd == u"!ifndef")
    {
        const bool parent = active();
        const bool defined = defines.contains(arg(toks, 1));
        const bool cond = cmd == u"!ifdef" ? defined : !defined;

        conds.push_back({ parent, parent && cond, parent && cond, false, ln });
        return;
    }

    if (cmd == u"!if")
    {
        return ifLine(file, ln, toks);
    }

    if (cmd == u"!else")
    {
        return elseLine(file, ln);
    }

    if (cmd == u"!endif")
    {
        if (conds.empty())
        {
            error(file, ln, 1, u"!endif without !if");
            return;
        }

        conds.pop_back();
        return;
    }

    if (cmd == u"!include")
    {
        return include(file, ln, toks, depth);
    }

    if (cmd == u"!macro")
    {
        return beginMacro(file, ln, toks);
    }

    if (cmd == u"!macroend")
    {
        error(file, ln, 1, u"!macroend without !macro");
        return;
    }

    if (cmd == u"!insertmacro")
    {
        return insertMacro(file, ln, off, toks, depth);
    }

    if (cmd == u"!error")
    {
        error(file, ln, 1, arg(toks, 1));
        return;
    }

    if (cmd == u"!warning")
    {
        warn(file, ln, 1, arg(toks, 1));
        return;
    }

    error(file, ln, toks[0].col, u"unknown preprocessor directive '" + toks[0].text + u"'");
}

void Processor::define(int file, int ln, const Toks& toks)
{
    if (toks.size() < 2)
    {
        error(file, ln, 1, u"!define needs a name");
        return;
    }

    const U16 name = arg(toks, 1);

    if (reserved().contains(name))
    {
        error(file, ln, toks[1].col, u"'" + name + u"' is a reserved constant name");
        return;
    }

    U16 val = toks.size() == 2 ? U16(u"1") : U16();

    for (std::size_t i = 2; i < toks.size(); ++i)
    {
        val += (i > 2 ? u" " : u"") + toks[i].text;
    }

    defines[name] = val;
}

void Processor::ifLine(int file, int ln, const Toks& toks)
{
    const bool parent = active();
    bool cond = false;

    if (parent)
    {
        if (toks.size() == 4 && (arg(toks, 2) == u"==" || arg(toks, 2) == u"!="))
        {
            cond = (arg(toks, 1) == arg(toks, 3)) == (arg(toks, 2) == u"==");
        }
        else if (toks.size() == 2)
        {
            cond = !arg(toks, 1).empty() && arg(toks, 1) != u"0";
        }
        else
        {
            error(file, ln, 1, u"!if expects: !if value | !if a == b | !if a != b");
        }
    }

    conds.push_back({ parent, parent && cond, parent && cond, false, ln });
}

void Processor::elseLine(int file, int ln)
{
    if (conds.empty() || conds.back().seenElse)
    {
        error(file, ln, 1, u"!else without !if");
        return;
    }

    CondFrame& frame = conds.back();
    frame.seenElse = true;
    frame.active = frame.parentActive && !frame.taken;
    frame.taken = frame.taken || frame.active;
}

void Processor::include(int file, int ln, const Toks& toks, int depth)
{
    if (depth >= kMaxIncludeDepth)
    {
        error(file, ln, 1, "includes nested deeper than " + std::to_string(kMaxIncludeDepth));
        return;
    }

    if (toks.size() != 2)
    {
        error(file, ln, 1, u"!include expects one file name");
        return;
    }

    std::string resolved;
    std::string err;
    const auto data = loadInclude(res.files[std::size_t(file)].name, arg(toks, 1), &resolved, &err);

    if (!data)
    {
        error(file, ln, toks[1].col, err);
        return;
    }

    for (int f = file; f >= 0; f = res.files[std::size_t(f)].parent)
    {
        if (res.files[std::size_t(f)].name == resolved)
        {
            error(file, ln, 1, "include cycle: " + resolved);
            return;
        }
    }

    const int idx = addFile(resolved, file, ln);

    processText(idx, decode(*data), depth + 1);
}

void Processor::beginMacro(int file, int ln, const Toks& toks)
{
    if (toks.size() < 2)
    {
        error(file, ln, 1, u"!macro needs a name");
        return;
    }

    collecting = true;
    macroName = arg(toks, 1);
    macroDef = Macro();

    for (std::size_t i = 2; i < toks.size(); ++i)
    {
        macroDef.params.push_back(toks[i].text);
    }

    macroFile = file;
    macroLine = ln;
}

void Processor::insertMacro(int file, int ln, int off, const Toks& toks, int depth)
{
    if (toks.size() < 2)
    {
        error(file, ln, 1, u"!insertmacro needs a macro name");
        return;
    }

    const auto it = macros.find(Str::lower(toks[1].text));

    if (it == macros.end())
    {
        error(file, ln, toks[1].col, u"undefined macro '" + toks[1].text + u"'");
        return;
    }

    const Macro macro = it->second; // a copy: the body may (re)define macros

    if (toks.size() - 2 != macro.params.size())
    {
        error(file, ln, 1,
              u"macro '" + toks[1].text + u"' takes " + num(long(macro.params.size())) + u" argument(s), got " +
                  num(long(toks.size()) - 2));
        return;
    }

    if (macroDepth >= kMaxMacroDepth)
    {
        error(file, ln, 1, "macros nested deeper than " + std::to_string(kMaxMacroDepth));
        return;
    }

    ++macroDepth;

    for (const auto& bl : macro.body)
    {
        U16 text = bl.text;

        for (std::size_t p = 0; p < macro.params.size(); ++p)
        {
            text = Str::replaceAll(text, u"${" + macro.params[p] + u"}", toks[2 + p].text);
        }

        handleLine(bl.file, bl.line, off, text, depth);
    }

    --macroDepth;
}

} // namespace updraft::uds
