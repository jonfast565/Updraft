#include "updraft/script_text/ScriptLint.h"

#include "Checker.h"
#include "updraft/base/Text.h"
#include "updraft/script_text/ScriptWarning.h"

#include <cctype>

namespace updraft::fleet
{

using base::Text;

bool ScriptLint::isWordChar(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

bool ScriptLint::hasToken(std::string_view line, std::string_view prefix, std::size_t least)
{
    for (std::size_t at = line.find(prefix); at != std::string_view::npos; at = line.find(prefix, at + 1))
    {
        if (at > 0 && isWordChar(line[at - 1]))
        {
            continue;
        }

        const std::size_t from = at + prefix.size();
        std::size_t length = 0;

        while (from + length < line.size() && (isWordChar(line[from + length]) || line[from + length] == '-'))
        {
            ++length;
        }

        if (length >= least)
        {
            return true;
        }
    }

    return false;
}

// Tokens with a known beginning, long enough to be one.
bool ScriptLint::knownToken(std::string_view line)
{
    struct Prefix
    {
        const char* text;
        std::size_t rest;
    };

    static const Prefix prefixes[] =
    {
        {
            "ghp_",
            30
        },
        {
            "gho_",
            30
        },
        {
            "ghs_",
            30
        },
        {
            "github_pat_",
            30
        },
        {
            "glpat-",
            16
        },
        {
            "xoxb-",
            20
        },
        {
            "xoxp-",
            20
        },
        {
            "AKIA",
            16
        },
        {
            "ASIA",
            16
        },
        {
            "sk_live_",
            16
        },
        {
            "sk-",
            32
        },
        {
            "AIza",
            30
        },
        {
            "npm_",
            30
        }
    };

    for (const Prefix& prefix : prefixes)
    {
        if (hasToken(line, prefix.text, prefix.rest))
        {
            return true;
        }
    }

    return Text::contains(line, "-----BEGIN ") && Text::contains(line, "PRIVATE KEY");
}

std::size_t ScriptLint::pastQuotes(std::string_view line, std::size_t i)
{
    while (i < line.size() && (line[i] == '"' || line[i] == '\'' || line[i] == ' '))
    {
        ++i;
    }

    return i;
}

// Whether something that looks like a value written out follows the name that ends at `end`.
bool ScriptLint::valueFollows(std::string_view low, std::size_t end, bool isOption)
{
    std::size_t i = pastQuotes(low, end);
    const bool assigned = i < low.size() && (low[i] == '=' || low[i] == ':');

    if (!assigned && !(isOption && i > end))
    {
        return false;
    }

    if (assigned)
    {
        ++i;
    }

    i = pastQuotes(low, i);

    const std::size_t from = i;

    while (i < low.size() && !std::isspace(static_cast<unsigned char>(low[i])) &&
           std::string_view("\"';,)").find(low[i]) == std::string_view::npos)
    {
        ++i;
    }

    return i - from >= 6 && std::string_view("$%<{(@[=!").find(low[from]) == std::string_view::npos;
}

bool ScriptLint::secretAfter(std::string_view low, std::string_view name)
{
    for (std::size_t at = low.find(name); at != std::string_view::npos; at = low.find(name, at + 1))
    {
        const bool isOption = at >= 2 && low[at - 1] == '-' && low[at - 2] == '-';
        if (valueFollows(low, at + name.size(), isOption))
        {
            return true;
        }
    }

    return false;
}

// `password=hunter22`, `"token": "abc..."`, `--password hunter22`, but not `password=$1` or `password=<yours>`.
bool ScriptLint::namedSecret(std::string_view line)
{
    static const char* const names[] =
    {
        "password", "passwd", "passphrase", "secret", "token", "api_key", "apikey", "api-key", "access_key",
        "private_key"
    };

    const std::string low = Text::lower(line);
    for (const char* name : names)
    {
        if (secretAfter(low, name))
        {
            return true;
        }
    }

    return false;
}

bool ScriptLint::looksSecret(std::string_view line)
{
    return knownToken(line) || namedSecret(line);
}

std::vector<ScriptWarning> ScriptLint::check(std::string_view interpreter, std::string_view body,
                                             const std::vector<std::string>& platforms)
{
    std::vector<ScriptWarning> out;

    Checker(interpreter, body, &out).run(platforms, kMaxOfAKind);
    return out;
}

} // namespace updraft::fleet
