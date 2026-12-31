#include "ReadOnlyCheck.h"

#include "../ScriptText.h"
#include "updraft/base/Text.h"
#include "updraft/uds/OpSpec.h"
#include "updraft/uds/OpTable.h"

#include <cstddef>
#include <string>

namespace updraft::uds
{

void ReadOnlyCheck::run(const ScriptUnit::ValidatorUse& use)
{
    const auto fail = [&](std::string msg)
    {
        if (use.page == "@requires")
        {
            msg = base::Text::replaceAll(msg, "page '@requires': validate function", "Requires check");
            msg = base::Text::replaceAll(msg, "page '@requires'", "Requires check");
            msg = base::Text::replaceAll(msg, "validate functions may", "check functions may");
        }

        m_unit.diags.push_back(m_unit.make(use.file, use.line, use.col, Diagnostic::Severity::Error, msg));
    };

    const int root = m_unit.prog.functionIndex(use.func);

    if (root < 0)
    {
        fail(ScriptText::fmt("page '%1': undefined validate function '%2'", { use.page, use.func }));
        return;
    }

    if (m_unit.prog.functions[std::size_t(root)].name.starts_with('.'))
    {
        fail(ScriptText::fmt("page '%1': a callback (%2) cannot be a validate function", { use.page, use.func }));
        return;
    }

    const Instr* forbidden = firstForbidden(root);

    if (!forbidden)
    {
        return;
    }

    const std::string where = forbidden->file >= 0 && forbidden->file < int(m_unit.prog.sources.size())
                                  ? ScriptText::fileName(m_unit.prog.sources[std::size_t(forbidden->file)])
                                  : std::string();

    // the line number goes in as Qt's chained arg() put it: into the lowest %N left, which a name may hold
    fail(ScriptText::qtArg(
        ScriptText::fmt(
            "page '%1': validate function '%2' uses %3 (%4:%5); validate functions may only read and compare",
            { use.page, use.func, forbidden->op, where }),
        ScriptText::num(forbidden->line)));
}

const Instr* ReadOnlyCheck::firstForbidden(int function) const
{
    std::vector<int> todo{ function };
    std::set<int> seen{ function };
    while (!todo.empty())
    {
        const int last = todo.back();

        todo.pop_back();

        if (const Instr* found = firstForbidden(m_unit.prog.functions[std::size_t(last)].code, &seen, &todo))
        {
            return found;
        }
    }

    return nullptr;
}

const Instr* ReadOnlyCheck::firstForbidden(const std::vector<Instr>& code, std::set<int>* seen, std::vector<int>* todo)
{
    for (const Instr& in : code)
    {
        const bool calls = in.op == "Call";

        if (calls && in.target >= 0 && seen->insert(in.target).second)
        {
            todo->push_back(in.target);
        }

        if (!calls && !onlyReads(in))
        {
            return &in;
        }
    }

    return nullptr;
}

bool ReadOnlyCheck::onlyReads(const Instr& in)
{
    if (in.op.starts_with("__") || in.op == "Return" || in.op == "Abort")
    {
        return true;
    }

    if (in.op == "Quit" || in.op == "MessageBox" || in.op == "RebootRequired")
    {
        return false;
    }

    const OpSpec* spec = OpTable::find(in.op);

    return spec && !spec->mutating;
}

} // namespace updraft::uds
