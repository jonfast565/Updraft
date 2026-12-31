#include "updraft/uds/FormSource.h"

#include "form/FormLines.h"
#include "form/FormReader.h"
#include "form/PageChanges.h"
#include "form/RequirementChanges.h"

namespace updraft::uds
{

using base::Text;

FormSource::Change FormSource::Change::refused(std::string why)
{
    FormSource::Change change;
    change.error = std::move(why);

    return change;
}

FormSource::Change FormSource::Change::byHand()
{
    return refused("Change this one in the script.");
}

FormSource::FormSource(std::string_view script)
    : m_lines(std::make_unique<const FormLines>(script))
{
    FormReader reader(*m_lines);

    m_pages = reader.takePages();
    m_requirements = reader.takeRequirements();
}

FormSource::~FormSource() = default;

std::string FormSource::programName() const
{
    return m_lines->programName();
}

std::string FormSource::shown(const std::string& text) const
{
    return m_lines->shown(text);
}

FormSource::Change FormSource::addPage(const std::string& title) const
{
    return PageChanges(*m_lines, m_pages).addPage(title);
}

FormSource::Change FormSource::retitle(int page, const std::string& title) const
{
    return PageChanges(*m_lines, m_pages).retitle(page, title);
}

FormSource::Change FormSource::removePage(int page) const
{
    return PageChanges(*m_lines, m_pages).removePage(page);
}

FormSource::Change FormSource::addField(int page, const std::string& kind) const
{
    return PageChanges(*m_lines, m_pages).addField(page, kind);
}

FormSource::Change FormSource::change(int page, int field, const FieldIR& to) const
{
    return PageChanges(*m_lines, m_pages).change(page, field, to);
}

FormSource::Change FormSource::move(int page, int field, int by) const
{
    return PageChanges(*m_lines, m_pages).move(page, field, by);
}

FormSource::Change FormSource::removeField(int page, int field) const
{
    return PageChanges(*m_lines, m_pages).removeField(page, field);
}

FormSource::Change FormSource::addRequirement(const Requirement& r) const
{
    return RequirementChanges(*m_lines, m_requirements).add(r);
}

FormSource::Change FormSource::changeRequirement(int index, const Requirement& to) const
{
    return RequirementChanges(*m_lines, m_requirements).change(index, to);
}

FormSource::Change FormSource::removeRequirement(int index) const
{
    return RequirementChanges(*m_lines, m_requirements).remove(index);
}

std::string FormSource::apply(std::string_view script, const std::vector<Edit>& edits)
{
    std::vector<std::string> lines = Text::split(script, '\n');

    for (auto e = edits.rbegin(); e != edits.rend(); ++e)
    {
        const auto at = lines.erase(lines.begin() + (e->line - 1));

        lines.insert(at, e->lines.begin(), e->lines.end());
    }

    return Text::join(lines, "\n");
}

} // namespace updraft::uds
