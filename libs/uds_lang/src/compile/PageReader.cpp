#include "PageReader.h"

#include "../Names.h"
#include "updraft/base/Regex.h"
#include "updraft/uds/ScriptWords.h"
#include "updraft/uds/Strings.h"

#include <algorithm>

namespace updraft::uds
{

void PageReader::pageEnd(const Line& l)
{
    if (!m_open)
    {
        err(l, "PageEnd without Page custom");
        return;
    }

    if (!m_skipped)
    {
        if (m_page.fields.empty())
        {
            err(l, T::fmt("Page custom '%1' has no Field", { m_page.id }));
        }
        else
        {
            m_prog.pages.push_back(m_page);
        }
    }

    m_open = false;
}

void PageReader::field(const Line& l, const Words& t)
{
    if (!m_open)
    {
        err(l, "Field is only allowed between 'Page custom' and 'PageEnd'");
        return;
    }

    customField(l, t);
}

void PageReader::page(const Line& l, Words t, const std::string& suffixOs)
{
    if (m_open)
    {
        err(l, "Page inside a custom page (missing PageEnd?)");
        return;
    }

    if (t.size() < 2)
    {
        err(l, "Page needs a type");
        return;
    }

    const std::string type = T::lower(t[1].text);

    if (!T::has(ScriptWords::pageTypes(), type))
    {
        err(l, t[1], T::fmt("unknown page type '%1'", { t[1].text }));
        return;
    }

    if (type == "custom")
    {
        beginCustomPage(l, t, suffixOs);
        return;
    }

    if (otherOs(suffixOs))
    {
        return;
    }

    PageIR p;
    p.type = type;

    for (std::size_t i = 2; i < t.size(); ++i)
    {
        if (!checkString(l, t[i], t[i].text))
        {
            return;
        }

        p.args.push_back(t[i].text);
    }

    m_prog.pages.push_back(p);
}

void PageReader::beginCustomPage(const Line& l, Words& t, const std::string& suffixOs)
{
    std::string validate;
    Word validateTok;

    if (!t[t.size() - 2].startsQuoted && T::ieq(t[t.size() - 2].text, "/validate"))
    {
        validateTok = t.back();
        validate = validateTok.text;
        t.pop_back();
        t.pop_back();
    }

    for (std::size_t i = 2; i < t.size(); ++i)
    {
        if (!t[i].startsQuoted && t[i].text.starts_with('/'))
        {
            err(l, t[i], T::fmt("unknown or incomplete Page flag '%1' (expected /validate Function)", { t[i].text }));
            return;
        }
    }

    if (t.size() < 3 || t.size() > 4)
    {
        err(l, "expected: Page custom \"id\" [\"Title\"] [/validate Function]");
        return;
    }

    if (!Names::ascii(t[2].text, false, "", "_.-"))
    {
        err(l, t[2], T::fmt("invalid page id '%1'", { t[2].text }));
        return;
    }

    if (!checkString(l, t[2], t[2].text))
    {
        return;
    }

    if (t.size() == 4 && !checkString(l, t[3], t[3].text))
    {
        return;
    }

    m_open = true;
    m_skipped = otherOs(suffixOs);
    m_page = PageIR();
    m_page.type = "custom";
    m_page.id = t[2].text;
    m_page.title = t.size() == 4 ? t[3].text : t[2].text;
    m_page.validate = validate;

    if (m_skipped)
    {
        return;
    }

    if (!validate.empty())
    {
        m_unit.validators.push_back({ validate, m_page.id, l.file, l.line, validateTok.col + l.colOffset });
    }

    if (!m_ids.insert(T::lower(m_page.id)).second)
    {
        err(l, t[2], T::fmt("duplicate page id '%1'", { m_page.id }));
    }
}

void PageReader::customField(const Line& l, const Words& t)
{
    if (m_skipped)
    {
        return;
    }

    FieldIR field;
    Words pos;

    if (!fieldFlags(l, t, &field, &pos))
    {
        return;
    }

    if (pos.size() < 3 || pos.size() > 4)
    {
        err(l, "expected: Field <text|check|dir|combo|radio> VAR \"label\" [\"default\"] [flags]");
        return;
    }

    if (fieldVariable(l, pos, &field) && fieldTexts(l, pos, &field) && fieldChoices(l, pos, &field))
    {
        m_page.fields.push_back(field);
    }
}

bool PageReader::fieldVariable(const Line& l, const Words& pos, FieldIR* field)
{
    field->kind = T::lower(pos[0].text);

    if (!T::has(ScriptWords::fieldKinds(), field->kind))
    {
        err(l, pos[0], T::fmt("unknown field kind '%1'", { pos[0].text }));
        return false;
    }

    field->var = T::upper(pos[1].text);

    if (!m_unit.vars.count(field->var))
    {
        err(l, pos[1], T::fmt("field variable '%1' must be declared with Var", { pos[1].text }));
        return false;
    }

    for (const FieldIR& other : m_page.fields)
    {
        if (other.var == field->var)
        {
            err(l, pos[1], T::fmt("variable '%1' is bound by two fields of this page", { pos[1].text }));
            return false;
        }
    }

    return true;
}

bool PageReader::fieldTexts(const Line& l, const Words& pos, FieldIR* field)
{
    field->label = pos[2].text;

    if (pos.size() == 4)
    {
        field->def = pos[3].text;
    }

    return checkString(l, pos[2], field->label) && (pos.size() != 4 || checkString(l, pos[3], field->def));
}

bool PageReader::fieldChoices(const Line& l, const Words& pos, FieldIR* field)
{
    const bool choice = field->kind == "combo" || field->kind == "radio";

    if (choice && field->options.size() < 2)
    {
        err(l, T::fmt("%1 fields need /options \"a|b|...\" with at least two choices", { field->kind }));
        return false;
    }

    if (!choice && !field->options.empty())
    {
        err(l, "/options only applies to combo and radio fields");
        return false;
    }

    if (field->kind == "check" && !field->pattern.empty())
    {
        err(l, "/pattern does not apply to check fields");
        return false;
    }

    if (choice && field->def.empty())
    {
        field->def = field->options.front();
    }

    if (choice && !T::has(field->options, field->def))
    {
        err(l, pos.back(), T::fmt("default '%1' is not one of the options", { field->def }));
        return false;
    }

    return true;
}

bool PageReader::fieldFlags(const Line& l, const Words& t, FieldIR* field, Words* pos)
{
    for (std::size_t i = 1; i < t.size(); ++i)
    {
        if (t[i].startsQuoted || !t[i].text.starts_with('/'))
        {
            pos->push_back(t[i]);
            continue;
        }

        const std::string flag = T::lower(t[i].text);
        const bool hasValue = i + 1 < t.size();
        bool ok = true;

        if (flag == "/required")
        {
            field->required = true;
        }
        else if (flag == "/if" && hasValue)
        {
            ok = fieldCondition(l, t[++i], field);
        }
        else if (flag == "/pattern" && hasValue)
        {
            ok = fieldPattern(l, t[++i], field);
        }
        else if (flag == "/options" && hasValue)
        {
            const Word& word = t[++i];

            ok = checkString(l, word, word.text);
            field->options = T::splitNonEmpty(word.text, '|');
        }
        else
        {
            err(l, t[i], T::fmt("unknown or incomplete Field flag '%1'", { t[i].text }));
            ok = false;
        }

        if (!ok)
        {
            return false;
        }
    }

    return true;
}

// Shown only while a checkbox above it on this page is ticked.
bool PageReader::fieldCondition(const Line& l, const Word& word, FieldIR* field)
{
    const std::string control = T::upper(word.text);

    const auto isControl = [&](const FieldIR& other)
    {
        return other.var == control;
    };

    const auto it = std::find_if(m_page.fields.begin(), m_page.fields.end(), isControl);
    if (it == m_page.fields.end() || it->kind != "check")
    {
        err(l, word, T::fmt("/if needs a check field earlier on this page, not '%1'", { word.text }));
        return false;
    }

    field->showIf = control;
    return true;
}

bool PageReader::fieldPattern(const Line& l, const Word& word, FieldIR* field)
{
    if (!checkString(l, word, word.text))
    {
        return false;
    }

    if (!base::Regex::compile(word.text))
    {
        err(l, word, T::fmt("invalid regular expression '%1'", { word.text }));
        return false;
    }

    field->pattern = word.text;
    return true;
}

void PageReader::finish(const Line& last)
{
    if (!m_open)
    {
        return;
    }

    m_unit.diags.push_back(m_unit.make(last.file, last.line, 1, Diagnostic::Severity::Error,
                                       T::fmt("Page custom '%1' without PageEnd", { m_page.id })));
    m_open = false;
}

} // namespace updraft::uds
