#include "updraft/uds/Strings.h"

#include "CommandLine.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"

#include <charconv>
#include <map>

namespace updraft::uds
{

namespace
{

bool isNameChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

std::string upper(std::string_view s)
{
    std::string text(s);

    for (char& c : text)
    {
        if (c >= 'a' && c <= 'z')
        {
            c = char(c - 'a' + 'A');
        }
    }

    return text;
}

std::optional<char> escapeChar(char c)
{
    static const std::map<char, char> table =
    {
        {
            'n',
            '\n'
        },
        {
            'r',
            '\r'
        },
        {
            't',
            '\t'
        },
        {
            '"',
            '"'
        },
        {
            '\'',
            '\''
        },
        {
            '`',
            '`'
        },
        {
            '\\',
            '\\'
        }
    };

    const auto it = table.find(c);

    return it == table.end() ? std::nullopt : std::optional<char>(it->second);
}

// The bytes of the UTF-8 character starting at `i` (for error messages).
std::string_view charAt(std::string_view s, size_t i)
{
    size_t n = 1;

    while (i + n < s.size() && (static_cast<unsigned char>(s[i + n]) & 0xC0) == 0x80)
    {
        ++n;
    }

    return s.substr(i, n);
}

using OnText = std::function<void(std::string_view)>;
using OnVar = std::function<bool(const std::string&, std::string*)>;

bool fail(std::string* error, std::string msg)
{
    if (error)
    {
        *error = std::move(msg);
    }

    return false;
}

// `$(NAME)` at s[i] == '$': on success `*end` is the index of ')'.
bool parenthesized(std::string_view s, size_t i, size_t* end, const OnVar& var, std::string* error)
{
    const size_t close = s.find(')', i + 2);

    if (close == std::string_view::npos || close == i + 2)
    {
        return fail(error, "unterminated or empty $(...) reference");
    }

    const std::string name = upper(s.substr(i + 2, close - i - 2));

    for (char ch : name)
    {
        if (!isNameChar(ch))
        {
            return fail(error, "invalid variable name '" + name + "'");
        }
    }

    *end = close;

    return var(name, error);
}

// Walks the string; `onText` receives literal text, `var` receives variable names.
bool walk(std::string_view s, const OnText& onText, const OnVar& var, std::string* error)
{
    for (size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] != '$')
        {
            onText(s.substr(i, 1));
            continue;
        }

        if (i + 1 >= s.size())
        {
            return fail(error, "stray '$' at end of string (use $$ for a literal $)");
        }

        const char n = s[i + 1];

        if (n == '$')
        {
            onText("$");
            ++i;
            continue;
        }

        const auto escape = n == '\\' && i + 2 < s.size() ? escapeChar(s[i + 2]) : std::nullopt;

        if (n == '\\' && !escape)
        {
            return fail(error, "invalid escape '$\\" +
                                   std::string(i + 2 < s.size() ? charAt(s, i + 2) : std::string_view()) + "'");
        }

        if (escape)
        {
            onText(std::string_view(&*escape, 1));
            i += 2;
            continue;
        }

        size_t end = 0;

        if (n == '(' && !parenthesized(s, i, &end, var, error))
        {
            return false;
        }

        if (n == '(')
        {
            i = end;
            continue;
        }

        if (!isNameChar(n))
        {
            return fail(error, "stray '$' (use $$ for a literal $)");
        }

        size_t j = i + 1;

        while (j < s.size() && isNameChar(s[j]))
        {
            ++j;
        }

        if (!var(upper(s.substr(i + 1, j - i - 1)), error))
        {
            return false;
        }

        i = j - 1;
    }

    return true;
}

}

std::optional<long long> Strings::integer(std::string_view s)
{
    const std::string trimmed = base::Text::trimmedUnicode(s);
    std::string_view text = trimmed;

    if (text.size() > 1 && text.front() == '+' && text[1] != '-')
    {
        text.remove_prefix(1); // "+12" but not "+-1"
    }

    long long n = 0;

    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), n);
    if (text.empty() || ec != std::errc() || end != text.data() + text.size())
    {
        return std::nullopt;
    }

    return n;
}

bool Strings::byOp(std::string_view op, int cmp, std::string_view prefix, bool* known)
{
    static const std::map<std::string_view, std::function<bool(int)>> ops =
    {
        {
            "==",
            [](int c)
            {
                return c == 0;
            }
        },
        {
            "!=",
            [](int c)
            {
                return c != 0;
            }
        },
        {
            "<",
            [](int c)
            {
                return c < 0;
            }
        },
        {
            "<=",
            [](int c)
            {
                return c <= 0;
            }
        },
        {
            ">",
            [](int c)
            {
                return c > 0;
            }
        },
        {
            ">=",
            [](int c)
            {
                return c >= 0;
            }
        },
    };

    *known = false;

    if (op.substr(0, prefix.size()) != prefix)
    {
        return false;
    }

    const auto it = ops.find(op.substr(prefix.size()));

    if (it == ops.end())
    {
        return false;
    }

    *known = true;

    return it->second(cmp);
}

bool Strings::validateInterpolation(std::string_view s, const std::function<bool(const std::string&)>& onVar,
                                    std::string* error)
{
    const auto onText = [](std::string_view) {};

    const auto var = [&](const std::string& name, std::string* err)
    {
        return onVar(name) || fail(err, "undefined variable $" + name);
    };

    return walk(s, onText, var, error);
}

std::optional<std::string> Strings::interpolate(std::string_view s, const Lookup& lookup, std::string* error)
{
    std::string out;

    out.reserve(s.size());

    const auto onText = [&](std::string_view t)
    {
        out += t;
    };

    const auto var = [&](const std::string& name, std::string* err)
    {
        const auto currentLookup = lookup(name);

        if (!currentLookup)
        {
            return fail(err, "undefined variable $" + name);
        }

        out += *currentLookup;
        return true;
    };

    const bool ok = walk(s, onText, var, error);

    return ok ? std::optional<std::string>(std::move(out)) : std::nullopt;
}

std::optional<std::string> Strings::interpolateCommand(std::string_view s, const Lookup& lookup, std::string* error)
{
    CommandLine line;

    const auto onText = [&](std::string_view t)
    {
        line.text(t);
    };

    const auto var = [&](const std::string& name, std::string* err)
    {
        const auto currentLookup = lookup(name);

        if (!currentLookup)
        {
            return fail(err, "undefined variable $" + name);
        }

        line.value(*currentLookup);
        return true;
    };

    const bool ok = walk(s, onText, var, error);

    return ok ? std::optional<std::string>(line.take()) : std::nullopt;
}

std::string Strings::batchProblem(std::string_view raw, std::string_view line, const Lookup& lookup)
{
    const auto words = base::Text::splitCommand(line);
    std::string program = words.empty() ? std::string() : base::Text::lower(normalizePath(words[0]));

    program.erase(0, program.rfind('/') + 1);

    const auto ends = [&](std::string_view with)
    {
        return program.size() >= with.size() && program.compare(program.size() - with.size(), with.size(), with) == 0;
    };

    if (!ends(".bat") && !ends(".cmd") && program != "cmd" && program != "cmd.exe")
    {
        return {};
    }

    std::string why;

    const auto onVar = [&](const std::string& n)
    {
        if (lookup(n).value_or(std::string()).find_first_of("\"%!^&|<>\r\n") != std::string::npos)
        {
            why = "$" + n + " holds a character that cmd.exe would act on; it can't be given to " + program;
        }

        return true;
    };

    validateInterpolation(raw, onVar, nullptr);
    return why;
}

// Every quotation mark is at the start or the end of a word, and none is text.
bool Strings::readsTheSame(const std::string& line)
{
    bool inside = false;
    for (std::size_t i = 0; i < line.size(); ++i)
    {
        if (line[i] != '"')
        {
            continue;
        }

        const char beside = inside ? (i + 1 < line.size() ? line[i + 1] : ' ') : (i > 0 ? line[i - 1] : ' ');
        if ((beside != ' ' && beside != '\t') || (i > 0 && line[i - 1] == '\\'))
        {
            return false;
        }

        inside = !inside;
    }

    return true;
}

// As CommandLineToArgvW undoes it.
std::string Strings::windowsWord(const std::string& word)
{
    // "%1": what it becomes may have spaces
    if (!word.empty() && word.find_first_of(" \t\n\v\"%") == std::string::npos)
    {
        return word;
    }

    std::string out = "\"";
    std::size_t slashes = 0;

    for (const char c : word)
    {
        if (c == '\\')
        {
            ++slashes;
            continue;
        }

        out.append(c == '"' ? slashes * 2 + 1 : slashes, '\\');
        slashes = 0;
        out += c;
    }

    out.append(slashes * 2, '\\');
    return out + '"';
}

std::string Strings::windowsCommand(const std::string& line)
{
    if (readsTheSame(line))
    {
        return line;
    }

    std::string out;

    for (const std::string& w : base::Text::splitCommand(line))
    {
        out += (out.empty() ? "" : " ") + windowsWord(w);
    }

    return out;
}

bool Strings::hasVariables(std::string_view s)
{
    bool found = false;
    const auto onText = [](std::string_view) {};

    const auto var = [&](const std::string&, std::string*)
    {
        found = true;
        return true;
    };

    walk(s, onText, var, nullptr);
    return found;
}

std::optional<std::string> Strings::unescapeLiteral(std::string_view s)
{
    const auto lookup = [](const std::string&)
    {
        return std::nullopt;
    };

    return interpolate(s, lookup, nullptr);
}

std::string Strings::normalizePath(std::string_view p)
{
    return base::Text::replaceAll(p, "\\", "/");
}

bool Strings::compareValues(std::string_view op, std::string_view a, std::string_view b)
{
    const auto ia = integer(a);
    const auto ib = integer(b);
    const int c = ia && ib ? (*ia < *ib ? -1 : (*ia > *ib ? 1 : 0)) : a.compare(b);
    bool known = false;

    return byOp(op, c < 0 ? -1 : (c > 0 ? 1 : 0), "", &known);
}

std::optional<bool> Strings::compareVersions(std::string_view op, std::string_view a, std::string_view b)
{
    const auto va = base::Version::parse(std::string(a));
    const auto vb = base::Version::parse(std::string(b));

    if (!va || !vb)
    {
        return std::nullopt;
    }

    bool known = false;
    const bool found = byOp(op, base::Version::compare(*va, *vb), "V", &known);

    return known ? std::optional<bool>(found) : std::nullopt;
}

} // namespace updraft::uds
