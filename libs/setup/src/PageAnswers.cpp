#include "PageAnswers.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <set>

namespace updraft::setup
{

using namespace uds;
using base::Text;

bool PageAnswers::refuse(std::string* err, const std::string& why)
{
    if (err)
    {
        *err = why;
    }

    return false;
}

bool PageAnswers::fill(const Check& check, std::string* err)
{
    // /PAGE.id.VAR=value: the page must exist and own the field, and must not contradict --set.
    for (const PageAnswer& answer : m_options.pageAnswers)
    {
        if (!apply(answer, err))
        {
            return false;
        }
    }

    m_applied = true; // the wizard calls this again at install time, after the user may have changed answers
    m_options.pageAnswers.clear();

    for (const PageIR& page : m_program.pages)
    {
        if (page.type == "custom" && !fillFields(page, err))
        {
            return false;
        }
    }

    for (const PageIR& page : m_program.pages)
    {
        if (page.type != "custom" || page.validate.empty())
        {
            continue;
        }

        if (std::string why; !check(page, &why))
        {
            return refuse(err, "page '" + page.id + "': " + why);
        }
    }

    return true;
}

const PageIR* PageAnswers::customPage(const std::string& id) const
{
    const PageIR* found = nullptr;

    for (const PageIR& page : m_program.pages)
    {
        if (page.type == "custom" && Text::equalsIgnoreCase(page.id, id))
        {
            found = &page;
        }
    }

    return found;
}

bool PageAnswers::apply(const PageAnswer& answer, std::string* err)
{
    const PageIR* page = customPage(answer.page);

    if (!page)
    {
        return refuse(err, "/PAGE." + answer.page + "." + answer.var + ": the script has no custom page '" +
                               answer.page + "'");
    }

    const auto hasVar = [&](const FieldIR& field)
    {
        return field.var == answer.var;
    };

    if (std::ranges::none_of(page->fields, hasVar))
    {
        return refuse(err,
                      "/PAGE." + page->id + "." + answer.var + ": page '" + page->id + "' has no field " + answer.var);
    }

    const auto given = m_options.vars.find(answer.var);
    if (given != m_options.vars.end() && given->second != answer.value && !m_applied)
    {
        return refuse(err, answer.var + " is given twice with different values (--set and /PAGE." + page->id + "." +
                               answer.var + ")");
    }

    m_options.vars[answer.var] = answer.value;
    return true;
}

bool PageAnswers::fillFields(const PageIR& page, std::string* err)
{
    std::set<std::string> hidden;
    for (const FieldIR& field : page.fields)
    {
        // a field that does not apply (its /if checkbox is off or itself hidden) keeps the script's default,
        // unchecked
        const auto shown = m_options.vars.find(field.showIf);
        if (!field.showIf.empty() &&
            (hidden.contains(field.showIf) || shown == m_options.vars.end() || shown->second != "1"))
        {
            hidden.insert(field.var);
            m_options.vars[field.var] = field.def;
            continue;
        }

        const auto it = m_options.vars.find(field.var);
        const std::string text = it != m_options.vars.end() ? it->second : field.def;
        std::string normalized;

        std::string why;

        // Defaults may still contain $VARS: validate them by their literal text, which is what a user would see.
        if (!validateField(field, text, &normalized, &why))
        {
            return refuse(err, "page '" + page.id + "': \"" + field.label + "\" " + why);
        }

        m_options.vars[field.var] = normalized;
    }

    return true;
}

// An answer that is still the script's own default is script text ($INSTDIR/data expands); anything the user
// typed or passed is data: '$' is escaped so it can never reference, or break on, a script variable.
std::map<std::string, std::string> PageAnswers::preset() const
{
    std::map<std::string, std::string> defaults;

    for (const PageIR& page : m_program.pages)
    {
        for (const FieldIR& field : page.fields)
        {
            defaults[field.var] = field.def;
        }
    }

    std::map<std::string, std::string> preset;

    for (const auto& [name, value] : m_options.vars)
    {
        const auto found = defaults.find(name);
        const bool isDefault = found != defaults.end() && found->second == value;

        preset[name] = isDefault ? value : Text::replaceAll(value, "$", "$$");
    }

    return preset;
}

} // namespace updraft::setup
