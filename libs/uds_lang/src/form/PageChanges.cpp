#include "PageChanges.h"

#include "../ScriptText.h"
#include "FormText.h"
#include "LineDraft.h"

#include <algorithm>
#include <map>

namespace updraft::uds
{

using T = ScriptText;
using base::Text;

const FormSource::Page* PageChanges::pageAt(int page) const
{
    return page >= 0 && page < int(m_pages.size()) ? &m_pages[std::size_t(page)] : nullptr;
}

const FormSource::Field* PageChanges::fieldAt(int page, int field) const
{
    const FormSource::Page* otherPage = pageAt(page);

    return otherPage && field >= 0 && field < int(otherPage->fields.size()) ? &otherPage->fields[std::size_t(field)]
                                                                            : nullptr;
}

std::string PageChanges::freePageId() const
{
    for (int n = 1;; ++n)
    {
        const std::string id = n == 1 ? "options" : "options" + std::to_string(n);

        const auto matches = [&](const FormSource::Page& p)
        {
            return T::ieq(p.id, id);
        };

        if (std::none_of(m_pages.begin(), m_pages.end(), matches))
        {
            return id;
        }
    }
}

FormSource::Change PageChanges::addPage(const std::string& title) const
{
    const std::string id = freePageId();
    const std::string variable = m_lines.freeVariable("text");
    FieldIR f;
    f.kind = "text";
    f.var = variable;
    f.label = "New text";
    const std::string head = "Page custom \"" + id + "\" " + FormText::quoted(title);

    if (!FormText::readsBack(head, { id, title }))
    {
        return FormSource::Change::refused("That title can't be written in a script.");
    }

    std::vector<std::string> block = { head, "  " + FormText::fieldText("Field", f), "PageEnd" };

    int install = 0;
    int lastPage = 0;
    int firstBlock = 0;

    for (int i = 1; i <= m_lines.count(); ++i)
    {
        const ScriptLine& line = m_lines.at(i);

        if (line.inMacro || !line.whole)
        {
            continue;
        }

        if (line.command == "page" && T::ieq(line.word(1), "instfiles") && !install)
        {
            install = i;
        }

        if (line.command == "page" || line.command == "pageend")
        {
            lastPage = i;
        }

        if (!firstBlock && (line.command == "section" || line.command == "function"))
        {
            firstBlock = i;
        }
    }

    if (!lastPage)
    {
        // the pages a script without any gets, which naming one would take away
        block.insert(block.begin(), { "Page welcome", "Page directory", "Page components" });
        block.insert(block.end(), { "Page instfiles", "Page finish", "" });
    }

    LineDraft draft(m_lines.all());

    m_lines.declare(variable, &draft);

    if (install || (!lastPage && firstBlock))
    {
        auto& at = draft.at(install ? install : firstBlock);

        at.insert(at.end() - 1, block.begin(), block.end());
    }
    else
    {
        for (const std::string& l : block)
        {
            draft.insertAfter(lastPage ? lastPage : m_lines.count(), l);
        }
    }

    return draft.done();
}

FormSource::Change PageChanges::retitle(int page, const std::string& title) const
{
    const FormSource::Page* otherPage = pageAt(page);

    if (!otherPage || !otherPage->editable)
    {
        return FormSource::Change::byHand();
    }

    const ScriptLine& line = m_lines.at(otherPage->first);
    std::string rest;

    const bool titled = line.tokens.size() > 3 && (line.tokens[3].startsQuoted || !T::ieq(line.word(3), "/validate"));
    for (std::size_t i = titled ? 4 : 3; i < line.tokens.size(); ++i)
    {
        rest += " " + (line.tokens[i].startsQuoted ? FormText::quoted(line.word(i)) : line.word(i));
    }

    const std::string text = line.word(0) + " " + line.word(1) + " " + FormText::quoted(otherPage->id) + " " +
                             FormText::quoted(title) + rest;

    if (title.empty())
    {
        return FormSource::Change::refused("A page needs a title.");
    }

    if (!FormText::readsBack(text, { otherPage->id, title }))
    {
        return FormSource::Change::refused("That title can't be written in a script.");
    }

    LineDraft draft(m_lines.all());
    draft.at(otherPage->first) = { line.indent() + text + line.tail() };

    return draft.done();
}

FormSource::Change PageChanges::removePage(int page) const
{
    const FormSource::Page* otherPage = pageAt(page);

    if (!otherPage || !otherPage->editable)
    {
        return FormSource::Change::byHand();
    }

    LineDraft draft(m_lines.all());

    for (int i = otherPage->first; i <= otherPage->last; ++i)
    {
        draft.remove(i);
    }

    for (const FormSource::Field& f : otherPage->fields)
    {
        m_lines.undeclare(f.ir.var, &draft);
    }

    return draft.done();
}

FormSource::Change PageChanges::addField(int page, const std::string& kind) const
{
    static const std::map<std::string, std::string> labels =
    {
        {
            "text",
            "New text"
        },
        {
            "check",
            "New checkbox"
        },
        {
            "dir",
            "New folder"
        },
        {
            "combo",
            "New dropdown"
        },
        {
            "radio",
            "New choice"
        }
    };

    const FormSource::Page* otherPage = pageAt(page);
    const auto label = labels.find(kind);

    if (!otherPage || !otherPage->editable || label == labels.end())
    {
        return FormSource::Change::byHand();
    }

    FieldIR f;
    f.kind = kind;
    f.var = m_lines.freeVariable(kind);
    f.label = label->second;

    if (kind == "combo" || kind == "radio")
    {
        f.options = { "First", "Second" };
    }

    if (kind == "check")
    {
        f.def = "0";
    }

    if (kind == "dir")
    {
        f.def = "$INSTDIR/data";
    }

    const ScriptLine& above = m_lines.at(otherPage->fields.empty() ? otherPage->first : otherPage->fields.back().line);
    LineDraft draft(m_lines.all());

    m_lines.declare(f.var, &draft);
    draft.insertBefore(otherPage->last,
                       above.indent() + (otherPage->fields.empty() ? "  " : "") + FormText::fieldText("Field", f));
    return draft.done();
}

FormSource::Change PageChanges::change(int page, int field, const FieldIR& to) const
{
    const FormSource::Field* otherField = fieldAt(page, field);

    if (!otherField || !otherField->editable)
    {
        return FormSource::Change::byHand();
    }

    FieldIR next = to;
    next.var = T::upper(next.var);

    if (const std::string why = FormText::checkField(next); !why.empty())
    {
        return FormSource::Change::refused(why);
    }

    const bool renamed = next.var != otherField->ir.var;

    if (renamed && m_lines.declared(next.var))
    {
        return FormSource::Change::refused("There is a variable " + next.var + " already.");
    }

    LineDraft draft(m_lines.all());

    if (renamed)
    {
        m_lines.rename(otherField->ir.var, next.var, &draft);
    }

    const ScriptLine& line = m_lines.at(otherField->line);

    draft.at(otherField->line) = { line.indent() + FormText::fieldText(line.word(0), next) + line.tail() };
    return draft.done();
}

FormSource::Change PageChanges::move(int page, int field, int by) const
{
    const FormSource::Field* otherField = fieldAt(page, field);
    const FormSource::Field* nextField = fieldAt(page, field + by);

    if (!otherField || !nextField)
    {
        return FormSource::Change::refused("It is at the end already.");
    }

    if (!otherField->editable || !nextField->editable)
    {
        return FormSource::Change::byHand();
    }

    const FormSource::Field *upper = by < 0 ? nextField : otherField, *lower = by < 0 ? otherField : nextField;

    if (lower->ir.showIf == upper->ir.var)
    {
        return FormSource::Change::refused("\"" + lower->ir.label + "\" has to stay below the checkbox it depends on.");
    }

    for (int i = upper->line; i <= lower->line; ++i)
    {
        if (m_lines.at(i).command.starts_with('!'))
        {
            return FormSource::Change::byHand(); // in or out of an !if
        }
    }

    LineDraft draft(m_lines.all());
    draft.at(otherField->line) = { ScriptLine::utf8(m_lines.at(nextField->line).raw) };
    draft.at(nextField->line) = { ScriptLine::utf8(m_lines.at(otherField->line).raw) };

    return draft.done();
}

FormSource::Change PageChanges::removeField(int page, int field) const
{
    const FormSource::Page* otherPage = pageAt(page);
    const FormSource::Field* otherField = fieldAt(page, field);

    if (!otherField || !otherField->editable)
    {
        return FormSource::Change::byHand();
    }

    if (otherPage->fields.size() == 1)
    {
        return FormSource::Change::refused("A page needs a field. Remove the page instead.");
    }

    LineDraft draft(m_lines.all());

    draft.remove(otherField->line);

    for (const FormSource::Field& other : otherPage->fields)
    {
        if (other.ir.showIf != otherField->ir.var)
        {
            continue;
        }

        if (!other.editable)
        {
            return FormSource::Change::refused("\"" + other.ir.label + "\" depends on it.");
        }

        FieldIR free = other.ir;

        free.showIf.clear();

        const ScriptLine& line = m_lines.at(other.line);

        draft.at(other.line) = { line.indent() + FormText::fieldText(line.word(0), free) + line.tail() };
    }

    m_lines.undeclare(otherField->ir.var, &draft);
    return draft.done();
}

} // namespace updraft::uds
