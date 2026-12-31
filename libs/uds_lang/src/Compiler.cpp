#include "updraft/uds/Compiler.h"

#include "compile/ReadOnlyCheck.h"
#include "Compiler.h"
#include "CorpusTap.h"
#include "Names.h"
#include "ScriptText.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/CompileResult.h"
#include "updraft/uds/Lexer.h"
#include "updraft/uds/PreprocessOptions.h"
#include "updraft/uds/Preprocessor.h"
#include "updraft/uds/ScriptWords.h"
#include "updraft/uds/Target.h"
#include "updraft/uds/Token.h"

#include <algorithm>
#include <memory>
#include <set>
#include <utility>

namespace updraft::uds
{

Compiler::Words Compiler::tokenize(const std::string& line, std::string* error)
{
    std::string why;
    Words out;

    for (const Token& t : Lexer::tokenize(line, &why))
    {
        out.push_back({ T::read(t.text), t.startsQuoted, t.col });
    }

    if (error && !why.empty())
    {
        *error = T::read(why);
    }

    return out;
}

Compiler::Compiler(const CompileOptions& o, PreprocessResult pp)
    : Compiler(std::make_unique<ScriptUnit>(o.target.os, T::read(o.payloadDir), std::move(pp)), o.target.id())
{}

Compiler::Compiler(std::unique_ptr<ScriptUnit> unit, const std::string& target)
    : LineReader(*unit),
      m_own(std::move(unit)),
      m_header(m_unit),
      m_flow(m_unit, m_block),
      m_commands(m_unit, m_block, m_flow)
{
    m_prog.target = target;

    for (const SourceLine& l : m_unit.pp.lines)
    {
        m_lines.push_back({ T::read(l.text), l.file, l.line, l.colOffset });
    }
}

CompileResult Compiler::run()
{
    m_unit.diags.assign(m_unit.pp.diagnostics.begin(), m_unit.pp.diagnostics.end());

    for (const auto& f : m_unit.pp.files)
    {
        m_prog.sources.push_back(T::read(f.name));
    }

    if (m_prog.sources.empty())
    {
        m_prog.sources.emplace_back();
    }

    prescan();

    for (const Line& l : m_lines)
    {
        if (m_unit.stop)
        {
            break;
        }

        handle(l);
    }

    finish();

    CompileResult result;
    result.diagnostics = m_unit.diags;

    if (!hasErrors(m_unit.diags))
    {
        result.program = m_prog;
    }

    return result;
}

void Compiler::prescan()
{
    for (const Line& l : m_lines)
    {
        const Words words = tokenize(l.text);

        if (words.empty())
        {
            continue;
        }

        const std::string lower = T::lower(words[0].text);
        if (lower == "function" && words.size() >= 2)
        {
            declareFunction(l, words[1]);
        }
        else if (lower == "langstring" && words.size() >= 2)
        {
            declareVar(l, words[1], "invalid LangString name '%1'");
        }
        else if (lower == "var")
        {
            declareVars(l, words);
        }
    }
}

void Compiler::declareVars(const Line& l, const Words& words)
{
    for (std::size_t i = 1; i < words.size(); ++i)
    {
        if (!T::ieq(words[i].text, "/GLOBAL"))
        {
            declareVar(l, words[i], "invalid variable name '%1'");
        }
    }
}

void Compiler::declareFunction(const Line& l, const Word& n)
{
    if (m_prog.functionIndex(n.text) >= 0)
    {
        err(l, n, T::fmt("function '%1' is defined twice", { n.text }));
    }
    else
    {
        m_prog.functions.push_back({ n.text, {} });
    }
}

void Compiler::declareVar(const Line& l, const Word& w, const char* invalid)
{
    const std::string upper = T::upper(w.text);
    if (!Names::upperIdent(upper))
    {
        err(l, w, T::fmt(invalid, { w.text }));
    }
    else if (Names::builtin(upper) || Names::isRegister(upper))
    {
        err(l, w, T::fmt("'%1' is a built-in variable", { w.text }));
    }
    else
    {
        m_unit.addVar(upper);
    }
}

void Compiler::finish()
{
    if (m_unit.usesAppDir)
    {
        m_prog.minFormat = std::max(m_prog.minFormat, 3);
    }

    const Line last = m_lines.empty() ? Line{} : m_lines.back();

    m_header.finish(last);

    if (m_blockKind != BlockKind::None)
    {
        m_unit.diags.push_back(m_unit.make(m_blockFile, m_blockLine, 1, Diagnostic::Severity::Error,
                                           m_blockKind == BlockKind::Section ? "Section without SectionEnd"
                                                                             : "Function without FunctionEnd"));
        closeBlock(last);
    }

    for (const ScriptUnit::ValidatorUse& v : m_unit.validators)
    {
        ReadOnlyCheck(m_unit).run(v);
    }

    for (const SectionUndoUse& u : m_undoes)
    {
        checkSectionUndo(u);
    }

    m_header.finishActivation();
}

void Compiler::checkSectionUndo(const SectionUndoUse& u)
{
    const std::string id = u.name.substr(3);

    const auto matches = [&](const SectionIR& s)
    {
        return T::ieq(s.id, id) || (s.id.empty() && T::ieq(s.name, id));
    };

    const bool found = std::any_of(m_prog.sections.begin(), m_prog.sections.end(), matches);
    if (!found)
    {
        m_unit.diags.push_back(
            m_unit.make(u.file, u.line, u.col, Diagnostic::Severity::Error,
                        T::fmt("unknown callback '%1' (un.<section id> needs a section with that id)", { u.name })));
    }
}

void Compiler::handle(const Line& l)
{
    std::string terr;
    const Words toks = tokenize(l.text, &terr);

    if (!terr.empty())
    {
        err(l, terr);
        return;
    }

    if (toks.empty())
    {
        return;
    }

    if (toks[0].text.starts_with("${"))
    {
        m_flow.read(l, toks, m_blockKind != BlockKind::None);
        return;
    }

    handleCommand(l, toks);
}

bool Compiler::labelDefinition(const Line& l, const Words& toks)
{
    const std::string& cmd = toks[0].text;

    if (toks.size() != 1 || cmd.size() < 2 || cmd.back() != ':')
    {
        return false;
    }

    const std::string name = cmd.substr(0, cmd.size() - 1);

    if (!Names::ascii(name, false, "_", "_"))
    {
        return false;
    }

    if (m_blockKind == BlockKind::None)
    {
        err(l, toks[0], "label outside Section/Function");
        return true;
    }

    if (!m_flow.live())
    {
        return true;
    }

    const std::string lower = base::Text::lower(name);
    if (!m_block.label(lower))
    {
        err(l, toks[0], T::fmt("label '%1' defined twice", { name }));
    }

    return true;
}

std::string Compiler::platformSuffix(std::string* cmd)
{
    std::string suffixOs;

    for (const char* os : { "windows", "macos", "linux", "haiku", "riscos" })
    {
        const std::string suf = std::string(".") + os;
        const std::u16string wide = base::Text::toUtf16(*cmd);

        if (wide.size() <= suf.size() || !T::ieq(base::Text::fromUtf16(wide.substr(wide.size() - suf.size())), suf))
        {
            continue;
        }

        suffixOs = os;

        *cmd = base::Text::fromUtf16(wide.substr(0, wide.size() - suf.size()));
    }

    return suffixOs;
}

void Compiler::handleCommand(const Line& l, const Words& toks)
{
    if (labelDefinition(l, toks))
    {
        return;
    }

    std::string cmd = toks[0].text;
    const std::string suffixOs = platformSuffix(&cmd);
    const std::string lc = T::lower(cmd);

    // header and structure
    if (lc == "section")
    {
        return beginSection(l, toks);
    }

    if (lc == "sectionend")
    {
        return endSection(l);
    }

    if (lc == "function")
    {
        return beginFunction(l, toks);
    }

    if (lc == "functionend")
    {
        return endFunction(l);
    }

    if (m_blockKind == BlockKind::None)
    {
        return m_header.read(l, toks, lc, suffixOs);
    }

    if (otherOs(suffixOs))
    {
        m_commands.check(l, toks, lc);
        return;
    }

    m_commands.read(l, toks, cmd, lc);
}

void Compiler::openBlock(BlockKind kind, const Line& l)
{
    m_blockKind = kind;
    m_blockLine = l.line;
    m_blockFile = l.file;
    m_block.clear();
}

void Compiler::closeBlock(const Line& at)
{
    m_flow.close(at);
    m_block.resolve(m_unit);

    if (m_blockKind == BlockKind::Section)
    {
        m_section.code = m_block.code();
        m_prog.sections.push_back(m_section);
    }
    else if (m_blockKind == BlockKind::Function && m_function >= 0)
    {
        m_prog.functions[std::size_t(m_function)].code = m_block.code();
    }

    m_blockKind = BlockKind::None;
    m_block.clear();
}

void Compiler::beginSection(const Line& l, const Words& t)
{
    if (m_blockKind != BlockKind::None)
    {
        err(l, "Section inside another Section/Function");
        return;
    }

    m_section = SectionIR();

    std::vector<std::string> positional;

    for (std::size_t i = 1; i < t.size(); ++i)
    {
        if (t[i].startsQuoted || !t[i].text.starts_with('/'))
        {
            positional.push_back(t[i].text);
            continue;
        }

        const std::string lower = T::lower(t[i].text);
        if (lower == "/o")
        {
            m_section.optional = true;
        }
        else if (lower == "/required")
        {
            m_section.required = true;
        }
        else
        {
            err(l, t[i], T::fmt("unknown Section flag '%1'", { t[i].text }));
        }
    }

    if (positional.empty() || positional.size() > 2)
    {
        err(l, "Section expects: Section \"Name\" [ID] [/o] [/required]");
    }

    if (m_section.optional && m_section.required)
    {
        err(l, "a Section cannot be both /o and /required");
    }

    if (!positional.empty())
    {
        m_section.name = positional[0];
    }

    if (positional.size() == 2)
    {
        m_section.id = positional[1];

        if (!m_sectionIds.insert(T::upper(m_section.id)).second)
        {
            err(l, T::fmt("duplicate section id '%1'", { m_section.id }));
        }
    }

    openBlock(BlockKind::Section, l);
}

void Compiler::endSection(const Line& l)
{
    if (m_blockKind != BlockKind::Section)
    {
        err(l, "SectionEnd without Section");
        return;
    }

    closeBlock(l);
}

void Compiler::beginFunction(const Line& l, const Words& t)
{
    if (m_blockKind != BlockKind::None)
    {
        err(l, "Function inside another Section/Function");
        return;
    }

    if (t.size() != 2)
    {
        err(l, "Function expects a name");
        return;
    }

    const std::string& text = t[1].text;

    if (!Names::ascii(text, false, "_.", "_."))
    {
        err(l, t[1], T::fmt("invalid function name '%1'", { text }));
    }

    const bool undo =
        text.size() >= 3 && (text[0] | 0x20) == 'u' && (text[1] | 0x20) == 'n' && text[2] == '.'; // "un." in any case
    if ((text.starts_with('.') || undo) && !T::hasIgnoreCase(ScriptWords::callbacks(), text))
    {
        // un.<section id>: runs when Modify removes that section (checked in finish(), sections may come later)
        if (undo && text.size() > 3)
        {
            m_undoes.push_back({ text, l.file, l.line, t[1].col + l.colOffset });
        }
        else
        {
            err(l, t[1], T::fmt("unknown callback '%1'", { text }));
        }
    }

    m_function = m_prog.functionIndex(text);
    openBlock(BlockKind::Function, l);
}

void Compiler::endFunction(const Line& l)
{
    if (m_blockKind != BlockKind::Function)
    {
        err(l, "FunctionEnd without Function");
        return;
    }

    closeBlock(l);
}

bool isBuiltinVariable(const std::string& u)
{
    return Names::builtin(u) || Names::isRegister(u);
}

bool isReadOnlyVariable(const std::string& u)
{
    return Names::readOnly(u);
}

CompileResult compileSource(const std::string& name, std::string_view source, const CompileOptions& given)
{
    const CorpusTap tap(given);
    const CompileOptions& options = tap.options();
    PreprocessOptions po;
    po.defines = options.defines;
    po.defines["OS"] = options.target.os;
    po.defines["ARCH"] = options.target.arch;
    po.includeRoot = options.includeRoot;
    po.readFile = options.readFile;
    Compiler compiler(options, Preprocessor::run(name, source, po));
    CompileResult result = compiler.run();

    tap.record(name, source, given, result);
    return result;
}

CompileResult compileFile(const std::string& path, const CompileOptions& o)
{
    const auto text = base::Fs::readFile(path, 4 * 1024 * 1024);

    if (!text)
    {
        CompileResult result;
        Diagnostic diagnostic;
        diagnostic.file = path;
        diagnostic.line = 1;
        diagnostic.message = "cannot read script (missing or larger than 4 MiB)";

        result.diagnostics.push_back(diagnostic);
        return result;
    }

    const std::string absolute = base::Fs::absolutePath(path);
    CompileOptions opts = o;

    if (opts.includeRoot.empty())
    {
        opts.includeRoot = absolute.substr(0, absolute.rfind('/') == 0 ? 1 : absolute.rfind('/'));
    }

    return compileSource(absolute, *text, opts);
}

void Compiler::addNew(const std::vector<Diagnostic>& found, std::set<std::string>* seen, std::vector<Diagnostic>* all)
{
    for (const Diagnostic& diagnostic : found)
    {
        if (seen->insert(diagnostic.toString()).second)
        {
            all->push_back(diagnostic);
        }
    }
}

std::vector<Diagnostic> lintSource(const std::string& name, std::string_view source, CompileOptions o)
{
    std::vector<Diagnostic> all;

    std::set<std::string> seen;
    for (const char* os : { "windows", "macos", "linux", "haiku" })
    {
        o.target = Target
        {
            os,
            "x64"
        };

        Compiler::addNew(compileSource(name, source, o).diagnostics, &seen, &all);
    }

    return all;
}

std::vector<Diagnostic> lintFile(const std::string& path, const CompileOptions& o)
{
    std::vector<Diagnostic> all;

    std::set<std::string> seen;
    for (const char* os : { "windows", "macos", "linux", "haiku" })
    {
        CompileOptions options = o;

        options.target = Target
        {
            os,
            "x64"
        };

        Compiler::addNew(compileFile(path, options).diagnostics, &seen, &all);
    }

    return all;
}

} // namespace updraft::uds
