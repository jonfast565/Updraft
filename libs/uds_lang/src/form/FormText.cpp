#include "FormText.h"

#include "../ScriptText.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Lexer.h"
#include "updraft/uds/ScriptWords.h"
#include "updraft/uds/Token.h"

#include <algorithm>

namespace updraft::uds
{

using T = ScriptText;
using base::Text;

bool FormText::validName(const std::string& s)
{
    const auto matches = [](char c)
    {
        return T::asciiLetter(c) || T::asciiDigit(c) || c == '_';
    };

    return !s.empty() && !T::asciiDigit(s[0]) && std::all_of(s.begin(), s.end(), matches);
}

// `text` between the quotes that need the fewest escapes. A text no quotes can hold comes out wrong, which written()
// notices.
std::string FormText::quoted(const std::string& text)
{
    const auto holds = [&text](char quote)
    {
        for (std::size_t i = 0; i < text.size(); ++i)
        {
            if (text[i] == '$' && i + 2 < text.size() && text[i + 1] == '\\')
            {
                i += 2;
                continue;
            }

            if (text[i] == quote)
            {
                return true;
            }
        }

        return false;
    };

    for (const char q : { '"', '\'', '`' })
    {
        if (!holds(q))
        {
            return q + text + q;
        }
    }

    return '"' + Text::replaceAll(text, "\"", "$\\\"") + '"';
}

// A field as a line of script, without its indent.
std::string FormText::fieldText(const std::string& command, const FieldIR& f)
{
    std::string text = command + " " + f.kind + " " + f.var + " " + quoted(f.label);

    if (!f.def.empty())
    {
        text += " " + quoted(f.def);
    }

    if (!f.options.empty())
    {
        text += " /options " + quoted(Text::join(f.options, "|"));
    }

    if (!f.pattern.empty())
    {
        text += " /pattern " + quoted(f.pattern);
    }

    if (f.required)
    {
        text += " /required";
    }

    if (!f.showIf.empty())
    {
        text += " /if " + f.showIf;
    }

    return text;
}

// Whether a line reads back as the words it was made of: some texts, like one that ends in "$\", can't be written.
bool FormText::readsBack(const std::string& line, const std::vector<std::string>& words)
{
    std::string open;
    const auto tokens = Lexer::tokenize(line, &open);
    std::size_t found = 0;

    for (const Token& t : tokens)
    {
        if (found < words.size() && t.text == words[found])
        {
            ++found;
        }
    }

    return open.empty() && line.find('\n') == std::string::npos && found == words.size();
}

std::vector<std::string> FormText::wordsOf(const FieldIR& f)
{
    std::vector<std::string> list = { f.kind, f.var, f.label };

    if (!f.def.empty())
    {
        list.push_back(f.def);
    }

    if (!f.options.empty())
    {
        list.push_back(Text::join(f.options, "|"));
    }

    if (!f.pattern.empty())
    {
        list.push_back(f.pattern);
    }

    return list;
}

std::string FormText::checkField(const FieldIR& f)
{
    if (!validName(f.var))
    {
        return "A variable is letters, digits and _, and doesn't start with a digit.";
    }

    if (isBuiltinVariable(T::upper(f.var)))
    {
        return "$" + f.var + " is one of Updraft's own variables.";
    }

    const bool choice = f.kind == "combo" || f.kind == "radio";
    if (choice && f.options.size() < 2)
    {
        return "It needs at least two choices.";
    }

    if (!readsBack(fieldText("Field", f), wordsOf(f)))
    {
        return "That text can't be written in a script.";
    }

    return {};
}

std::string FormText::requirementText(const std::string& command, const FormSource::Requirement& r)
{
    const auto plain = [](const std::string& s)
    {
        const auto matches = [](char c)
        {
            return T::asciiLetter(c) || T::asciiDigit(c) || c == '.' || c == '-' || c == '_';
        };

        return !s.empty() && std::all_of(s.begin(), s.end(), matches);
    };

    std::string text = command + " " + r.kind;

    for (const std::string& v : r.values)
    {
        text += " " + (plain(v) ? v : quoted(v));
    }

    for (const auto& [flag, value] : r.flags)
    {
        text += " " + flag + " " + quoted(value);
    }

    return text;
}

// What the compiler has against the line, by itself; "" when nothing.
std::string FormText::checkRequirement(const FormSource::Requirement& r)
{
    if (r.kind == "check")
    {
        return {}; // its function is in the script
    }

    const std::string text = requirementText("Requires", r);
    std::vector<std::string> words = { r.kind };

    words.insert(words.end(), r.values.begin(), r.values.end());

    if (!readsBack(text, words))
    {
        return "That text can't be written in a script.";
    }

    const std::string script =
        text + "\nProduct \"a\"\nName \"A\"\nVersion 1.0.0\nInstallDir \"$TEMP/a\"\nSection \"s\"\nSectionEnd\n";
    const auto compiled = compileSource("requirement", script, {});
    for (const Diagnostic& d : compiled.diagnostics)
    {
        if (d.severity == Diagnostic::Severity::Error && d.line == 1)
        {
            return d.message;
        }
    }

    return {};
}

} // namespace updraft::uds
