#include "FormLines.h"

#include "../ScriptText.h"

#include <algorithm>
#include <map>

namespace updraft::uds
{

using T = ScriptText;
using base::Text;

FormLines::FormLines(std::string_view script)
{
    const std::u16string all = Text::toUtf16(script);
    for (std::size_t at = 0; at <= all.size();)
    {
        const std::size_t end = std::min(all.find(u'\n', at), all.size());

        m_lines.emplace_back().raw = all.substr(at, end - at);
        at = end + 1;
    }

    parse();
}

void FormLines::parse()
{
    bool comment = false;
    bool continued = false;
    bool macro = false;
    int conditions = 0;
    for (ScriptLine& l : m_lines)
    {
        const bool inside = comment;
        const std::u16string code = Lexer::stripComments16(l.raw, &comment);
        const bool goesOn = Lexer::endsWithContinuation16(code);

        l.parse(code);
        l.whole = l.whole && !inside && !comment && !continued && !goesOn;

        if (!l.whole)
        {
            l.code = 0;
        }

        if (continued)
        {
            l.command.clear();
        }

        if (l.command == "!macro")
        {
            macro = true;
        }

        if (l.command == "!endif")
        {
            conditions = std::max(0, conditions - 1);
        }

        l.inMacro = macro;
        l.conditions = conditions;

        if (l.command == "!if" || l.command == "!ifdef" || l.command == "!ifndef")
        {
            ++conditions;
        }

        if (l.command == "!macroend")
        {
            macro = false;
        }

        continued = goesOn;
    }
}

std::string FormLines::header(const char* command) const
{
    for (const ScriptLine& l : m_lines)
    {
        if (l.command == command && !l.inMacro && l.tokens.size() > 1)
        {
            return l.word(1);
        }
    }

    return {};
}

std::string FormLines::programName() const
{
    const std::string name = header("name");

    return shown(name.empty() ? header("product") : name);
}

std::string FormLines::shown(const std::string& text) const
{
    std::string out = text;

    for (int depth = 0; depth < 4 && Text::contains(out, "$"); ++depth)
    {
        // one define may be made of another
        const std::string before = out;

        out = filledIn(out);

        if (out == before || out.size() > 4096)
        {
            return before;
        }
    }

    return out;
}

std::string FormLines::filledIn(std::string text) const
{
    for (const auto& [variable, command] : { std::pair{ "$NAME", "name" }, std::pair{ "$VERSION", "version" } })
    {
        if (Text::contains(text, variable))
        {
            text = Text::replaceAll(text, variable, header(command));
        }
    }

    for (const ScriptLine& line : m_lines)
    {
        if (line.command == "!define" && line.tokens.size() > 2)
        {
            text = Text::replaceAll(text, "${" + line.word(1) + "}", line.word(2));
        }
    }

    return text;
}

bool FormLines::declared(const std::string& variable) const
{
    const auto matches = [&](const ScriptLine& l)
    {
        if (l.command != "var" && l.command != "langstring")
        {
            return false;
        }

        for (std::size_t i = 1; i < l.tokens.size(); ++i)
        {
            if (T::ieq(l.word(i), variable))
            {
                return true;
            }
        }

        return false;
    };

    return std::any_of(m_lines.begin(), m_lines.end(), matches);
}

std::string FormLines::freeVariable(const std::string& kind) const
{
    static const std::map<std::string, std::string> stems =
    {
        {
            "text",
            "TEXT"
        },
        {
            "check",
            "CHECK"
        },
        {
            "dir",
            "FOLDER"
        },
        {
            "combo",
            "LIST"
        },
        {
            "radio",
            "CHOICE"
        }
    };

    const auto it = stems.find(kind);
    for (int n = 1;; ++n)
    {
        if (const std::string name = (it == stems.end() ? "FIELD" : it->second) + std::to_string(n); !declared(name))
        {
            return name;
        }
    }
}

// After the last variable that is always declared, else before the first page or section.
void FormLines::declare(const std::string& variable, LineDraft* d) const
{
    int after = 0;
    int before = 0;

    for (int i = 1; i <= int(m_lines.size()); ++i)
    {
        const ScriptLine& line = m_lines[std::size_t(i) - 1];

        if (line.inMacro || line.conditions || !line.whole)
        {
            continue;
        }

        if (line.command == "var")
        {
            after = i;
        }

        if (!before && (line.command == "page" || line.command == "section" || line.command == "function"))
        {
            before = i;
        }
    }

    const std::string text = "Var " + variable;
    if (after)
    {
        d->insertAfter(after, m_lines[std::size_t(after) - 1].indent() + text);
    }
    else if (before)
    {
        d->insertBefore(before, "");
        d->insertBefore(before, text);
    }
    else
    {
        d->insertAfter(int(m_lines.size()), text);
    }
}

void FormLines::undeclare(const std::string& variable, LineDraft* d) const
{
    std::vector<int> declarations;

    for (int i = 1; i <= int(m_lines.size()); ++i)
    {
        if (!declarationsAt(i, variable, *d, &declarations))
        {
            return;
        }
    }

    for (const int i : declarations)
    {
        const ScriptLine line = ScriptLine::of(d->now(i).front());
        const std::string rest = otherVariables(line, variable);
        const bool others = !rest.empty() && !T::ieq(rest, " /GLOBAL");
        if (others)
        {
            d->at(i) = { line.indent() + line.word(0) + rest + line.tail() };
        }
        else
        {
            d->remove(i);
        }
    }
}

bool FormLines::declarationsAt(int number, const std::string& variable, const LineDraft& d,
                               std::vector<int>* declarations) const
{
    const ScriptLine& line = m_lines[std::size_t(number) - 1];

    if (!line.whole && Text::contains(T::upper(ScriptLine::utf8(line.raw)), variable))
    {
        return false; // can't tell
    }

    for (const std::string& text : d.now(number))
    {
        const ScriptLine now = d.changed(number) ? ScriptLine::of(text) : line;

        if (now.uses(variable).empty())
        {
            continue;
        }

        if (now.command != "var")
        {
            return false;
        }

        declarations->push_back(number);
    }

    return true;
}

std::string FormLines::otherVariables(const ScriptLine& declaration, const std::string& variable)
{
    std::string others;

    for (std::size_t i = 1; i < declaration.tokens.size(); ++i)
    {
        if (!T::ieq(declaration.word(i), variable))
        {
            others += " " + declaration.word(i);
        }
    }

    return others;
}

void FormLines::rename(const std::string& from, const std::string& to, LineDraft* d) const
{
    const std::u16string name = Text::toUtf16(to);
    for (int i = 1; i <= int(m_lines.size()); ++i)
    {
        const ScriptLine& line = m_lines[std::size_t(i) - 1];
        const auto places = line.uses(from);

        if (places.empty())
        {
            continue;
        }

        std::u16string text = line.raw;

        for (auto at = places.rbegin(); at != places.rend(); ++at)
        {
            text.replace(*at, from.size(), name);
        }

        d->at(i) = { ScriptLine::utf8(text) };
    }
}

} // namespace updraft::uds
