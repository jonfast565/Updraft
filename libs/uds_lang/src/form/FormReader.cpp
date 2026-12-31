#include "FormReader.h"

#include "../ScriptText.h"
#include "FormText.h"
#include "updraft/uds/ScriptWords.h"

#include <algorithm>

namespace updraft::uds
{

using T = ScriptText;
using base::Text;

FormReader::FormReader(const FormLines& lines)
    : m_lines(lines)
{
    for (int i = 1; i <= m_lines.count(); ++i)
    {
        if (const ScriptLine& line = m_lines.at(i); line.command == "page" && T::ieq(line.word(1), "custom"))
        {
            readPage(i);
        }
        else if (line.command == "requires")
        {
            readRequirement(i);
        }
    }
}

void FormReader::readPage(int line)
{
    const ScriptLine& head = m_lines.at(line);
    FormSource::Page page;
    page.first = page.last = line;
    page.id = head.word(2);
    page.title = head.tokens.size() > 3 && (head.tokens[3].startsQuoted || !T::ieq(head.word(3), "/validate"))
                     ? head.word(3)
                     : page.id;
    page.editable = head.whole && !head.inMacro;

    for (int i = line + 1; i <= m_lines.count() && page.last == line; ++i)
    {
        const ScriptLine& otherLine = m_lines.at(i);

        if (otherLine.command == "pageend")
        {
            page.last = i;
        }

        if (otherLine.command == "field")
        {
            readField(i, &page);
        }

        if (otherLine.command == "page" || otherLine.command == "section" || otherLine.command == "function")
        {
            break;
        }
    }

    if (page.last == line)
    {
        page.editable = false;
    }

    if (!page.editable)
    {
        for (FormSource::Field& f : page.fields)
        {
            f.editable = false;
        }
    }

    m_pages.push_back(std::move(page));
}

void FormReader::readField(int line, FormSource::Page* page) const
{
    const ScriptLine& otherLine = m_lines.at(line);
    FormSource::Field field;
    field.line = line;
    field.editable = otherLine.whole;
    std::vector<std::string> words;

    for (std::size_t i = 1; i < otherLine.tokens.size(); ++i)
    {
        const std::string word = otherLine.word(i);
        const std::string flag = T::lower(word);
        const bool value = i + 1 < otherLine.tokens.size();
        if (otherLine.tokens[i].startsQuoted || !word.starts_with('/'))
        {
            words.push_back(word);
        }
        else if (flag == "/required")
        {
            field.ir.required = true;
        }
        else if (flag == "/if" && value)
        {
            field.ir.showIf = T::upper(otherLine.word(++i));
        }
        else if (flag == "/pattern" && value)
        {
            field.ir.pattern = otherLine.word(++i);
        }
        else if (flag == "/options" && value)
        {
            field.ir.options = T::splitNonEmpty(otherLine.word(++i), '|');
        }
        else
        {
            field.editable = false;
        }
    }

    if (words.size() < 3 || words.size() > 4)
    {
        field.editable = false;
    }

    words.resize(4);
    field.ir.kind = T::lower(words[0]);
    field.ir.var = T::upper(words[1]);
    field.ir.label = words[2];
    field.ir.def = words[3];

    if (!T::has(ScriptWords::fieldKinds(), field.ir.kind) || !FormText::validName(field.ir.var))
    {
        field.editable = false;
    }

    page->fields.push_back(std::move(field));
}

void FormReader::readRequirement(int line)
{
    const ScriptLine& otherLine = m_lines.at(line);
    FormSource::Requirement requirement;
    requirement.line = line;
    requirement.kind = T::lower(otherLine.word(1));
    requirement.always = otherLine.conditions == 0;
    requirement.editable =
        otherLine.whole && !otherLine.inMacro && T::has(ScriptWords::firstArgument("requires"), requirement.kind);

    const auto known = ScriptWords::flags("requires");
    for (std::size_t i = 2; i < otherLine.tokens.size(); ++i)
    {
        const std::string word = otherLine.word(i);

        if (Text::contains(word, "${"))
        {
            requirement.editable = false;
        }

        if (otherLine.tokens[i].startsQuoted || !word.starts_with('/'))
        {
            requirement.values.push_back(word);
            continue;
        }

        if (!T::has(known, T::lower(word)) || i + 1 >= otherLine.tokens.size())
        {
            requirement.editable = false;
        }

        requirement.flags.emplace_back(word, otherLine.word(++i));
    }

    if (requirement.values.empty())
    {
        requirement.editable = false;
    }

    m_requirements.push_back(std::move(requirement));
}

} // namespace updraft::uds
