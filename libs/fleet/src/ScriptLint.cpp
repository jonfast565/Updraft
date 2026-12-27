#include "updraft/fleet/ScriptLint.h"

#include "Checker.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/ScriptWarning.h"

namespace updraft::fleet
{

using base::Text;

bool ScriptLint::isWordChar(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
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

    for (const Prefix& p : prefixes)
    {
        for (std::size_t at = line.find(p.text); at != std::string_view::npos; at = line.find(p.text, at + 1))
        {
            if (at > 0 && isWordChar(line[at - 1]))
            {
                continue;
            }

            std::size_t n = at + std::string_view(p.text).size();
            std::size_t len = 0;

            while (n + len < line.size() && (isWordChar(line[n + len]) || line[n + len] == '-'))
            {
                ++len;
            }

            if (len >= p.rest)
            {
                return true;
            }
        }
    }

    return Text::contains(line, "-----BEGIN ") && Text::contains(line, "PRIVATE KEY");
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
        for (std::size_t at = low.find(name); at != std::string::npos; at = low.find(name, at + 1))
        {
            std::size_t i = at + std::string_view(name).size();
            const bool flag = at >= 2 && low[at - 1] == '-' && low[at - 2] == '-';

            while (i < low.size() && (low[i] == '"' || low[i] == '\'' || low[i] == ' '))
            {
                ++i;
            }

            const bool assigned = i < low.size() && (low[i] == '=' || low[i] == ':');

            if (!assigned && !(flag && i > at + std::string_view(name).size()))
            {
                continue;
            }

            if (assigned)
            {
                ++i;
            }

            while (i < low.size() && (low[i] == '"' || low[i] == '\'' || low[i] == ' '))
            {
                ++i;
            }

            const std::size_t from = i;

            while (i < low.size() && !std::isspace(static_cast<unsigned char>(low[i])) &&
                   std::string_view("\"';,)").find(low[i]) == std::string_view::npos)
            {
                ++i;
            }

            if (i - from >= 6 && std::string_view("$%<{(@[=!").find(low[from]) == std::string_view::npos)
            {
                return true;
            }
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
