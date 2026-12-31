#include "RequirementChanges.h"

#include "../ScriptText.h"
#include "FormText.h"
#include "LineDraft.h"

namespace updraft::uds
{

using T = ScriptText;
using base::Text;

// After the last one that always counts, else after the lines that say what the program is.
FormSource::Change RequirementChanges::add(const FormSource::Requirement& r) const
{
    if (const std::string why = FormText::checkRequirement(r); !why.empty())
    {
        return FormSource::Change::refused(why);
    }

    static const std::vector<std::string> head =
    {
        "product", "name", "version", "installdir", "requestexecutionlevel", "wizardicon", "wizardimage", "wizardcolor",
        "macbundleid"
    };

    int after = 0;
    int last = 0;

    for (int i = 1; i <= m_lines.count(); ++i)
    {
        const ScriptLine& line = m_lines.at(i);

        if (line.inMacro || line.conditions || !line.whole)
        {
            continue;
        }

        if (T::has(head, line.command))
        {
            after = i;
        }

        if (line.command == "requires")
        {
            last = i;
        }
    }

    LineDraft draft(m_lines.all());

    const std::string text = FormText::requirementText("Requires", r);
    if (last || after)
    {
        draft.insertAfter(last ? last : after, text);
    }
    else
    {
        draft.insertBefore(1, text);
    }

    return draft.done();
}

FormSource::Change RequirementChanges::change(int index, const FormSource::Requirement& to) const
{
    if (index < 0 || index >= int(m_requirements.size()) || !m_requirements[std::size_t(index)].editable)
    {
        return FormSource::Change::byHand();
    }

    if (const std::string why = FormText::checkRequirement(to); !why.empty())
    {
        return FormSource::Change::refused(why);
    }

    const int line = m_requirements[std::size_t(index)].line;
    const ScriptLine& otherLine = m_lines.at(line);
    LineDraft draft(m_lines.all());
    draft.at(line) = { otherLine.indent() + FormText::requirementText(otherLine.word(0), to) + otherLine.tail() };

    return draft.done();
}

FormSource::Change RequirementChanges::remove(int index) const
{
    if (index < 0 || index >= int(m_requirements.size()) || !m_requirements[std::size_t(index)].editable)
    {
        return FormSource::Change::byHand();
    }

    LineDraft draft(m_lines.all());

    draft.remove(m_requirements[std::size_t(index)].line);
    return draft.done();
}

} // namespace updraft::uds
