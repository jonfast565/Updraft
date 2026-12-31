#include "CodeBlock.h"

#include "../ScriptText.h"

namespace updraft::uds
{

Instr CodeBlock::instr(const char* name, int target)
{
    Instr one;
    one.op = name;
    one.target = target;

    return one;
}

Instr CodeBlock::jumpIfFalse(base::Json cond)
{
    Instr jump = instr("__jf");
    jump.data = std::move(cond);

    return jump;
}

int CodeBlock::add(Instr i)
{
    m_code.push_back(std::move(i));
    return next() - 1;
}

int CodeBlock::add(Instr i, const Line& l)
{
    i.line = l.line;
    i.file = l.file;
    return add(std::move(i));
}

void CodeBlock::patch(int idx, int target)
{
    if (idx >= 0 && idx < next())
    {
        m_code[std::size_t(idx)].target = target;
    }
}

bool CodeBlock::label(const std::string& name)
{
    return m_labels.emplace(name, next()).second;
}

void CodeBlock::resolve(ScriptUnit& unit)
{
    for (const Fixup& f : m_fixups)
    {
        const auto it = m_labels.find(ScriptText::lower(f.label));

        if (it == m_labels.end())
        {
            unit.diags.push_back(unit.make(f.file, f.line, f.col, Diagnostic::Severity::Error,
                                           ScriptText::fmt("undefined label '%1'", { f.label })));
            continue;
        }

        Instr& in = m_code[std::size_t(f.instr)];
        if (f.arg < 0)
        {
            in.target = it->second;
        }
        else
        {
            in.args[std::size_t(f.arg)] = ScriptText::num(it->second);
        }
    }
}

void CodeBlock::clear()
{
    m_code.clear();
    m_labels.clear();
    m_fixups.clear();
}

} // namespace updraft::uds
