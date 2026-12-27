#include "updraft/fleet/ScriptLint.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/ScriptLanguages.h"

#include <algorithm>
#include <set>

namespace updraft::fleet
{

using base::Text;
using Kind = ScriptWarning::Kind;

namespace
{

bool isShell(std::string_view id)
{
    return id == "sh" || id == "bash" || id == "zsh";
}

bool isWordChar(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

struct HiddenChar
{
    const char *utf8, *what;
};

// What an editor does not show, or shows as something else.
const HiddenChar kHidden[] =
{
    {
        "\xC2\xA0",
        "a no-break space (it looks like a space, but is not one to the interpreter)"
    },
    {
        "\xE2\x80\x8B",
        "a zero-width space"
    },
    {
        "\xE2\x80\x8C",
        "a zero-width character"
    },
    {
        "\xE2\x80\x8D",
        "a zero-width character"
    },
    {
        "\xE2\x81\xA0",
        "a zero-width character"
    },
    {
        "\xEF\xBB\xBF",
        "a byte order mark"
    },
    {
        "\xE2\x80\x8E",
        "a text direction mark"
    },
    {
        "\xE2\x80\x8F",
        "a text direction mark"
    },
    {
        "\xD8\x9C",
        "a text direction mark"
    },
    {
        "\xE2\x80\xAA",
        "a text direction control"
    },
    {
        "\xE2\x80\xAB",
        "a text direction control"
    },
    {
        "\xE2\x80\xAC",
        "a text direction control"
    },
    {
        "\xE2\x80\xAD",
        "a text direction control"
    },
    {
        "\xE2\x80\xAE",
        "a text direction control"
    },
    {
        "\xE2\x81\xA6",
        "a text direction control"
    },
    {
        "\xE2\x81\xA7",
        "a text direction control"
    },
    {
        "\xE2\x81\xA8",
        "a text direction control"
    },
    {
        "\xE2\x81\xA9",
        "a text direction control"
    },
    {
        "\xE2\x80\xA8",
        "a line separator the interpreter does not see as a new line"
    },
};

std::string hiddenIn(std::string_view line)
{
    for (const HiddenChar& h : kHidden)
    {
        if (Text::contains(line, h.utf8))
        {
            return h.what;
        }
    }

    for (const char c : line)
    {
        const auto u = static_cast<unsigned char>(c);
        if ((u < 0x20 && c != '\t' && c != '\r' && c != '\f') || u == 0x7F)
        {
            return "a control character";
        }
    }

    return {};
}

// Tokens with a known beginning, long enough to be one.
bool knownToken(std::string_view line)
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

            std::size_t n = at + std::string_view(p.text).size(), len = 0;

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
bool namedSecret(std::string_view line)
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

class Checker
{
public:
    Checker(std::string_view id, std::string_view body, std::vector<ScriptWarning>* out)
        : m_id(id),
          m_def(ScriptLanguages::find(id)),
          m_body(body),
          m_out(out)
    {}

    void run(const std::vector<std::string>& platforms, std::size_t most)
    {
        lineEndings();
        shebang();
        platformsWithout(platforms);

        int number = 0;
        for (std::size_t from = 0; from <= m_body.size();)
        {
            const std::size_t end = std::min(m_body.find('\n', from), m_body.size());
            line(m_body.substr(from, end - from), ++number, most);
            from = end + 1;
        }
    }

private:
    void add(Kind kind, int line, std::string text) { m_out->push_back({ kind, line, std::move(text) }); }

    std::string name() const { return m_def ? m_def->name : std::string(m_id); }

    void lineEndings()
    {
        const std::size_t crlf = m_body.find("\r\n");
        if (isShell(m_id) && crlf != std::string_view::npos)
        {
            add(Kind::LineEndings, 0,
                "The lines end the Windows way (CRLF). A shell reads the extra character as part of each command; use LF.");
        }

        const std::size_t lf = m_body.find('\n');
        if (m_id == "cmd" && lf != std::string_view::npos && (lf == 0 || m_body[lf - 1] != '\r'))
        {
            add(Kind::LineEndings, 0,
                "The lines end in LF. cmd can miss labels and mix up blocks in such a file; use CRLF.");
        }
    }

    void shebang()
    {
        const std::string program = ScriptLanguages::shebangProgram(m_body);

        if (program.empty())
        {
            return;
        }

        const auto d = ScriptLanguages::detect({}, m_body);

        if (const std::string why = ScriptLanguages::mismatch(m_id, m_body); !why.empty())
        {
            add(Kind::Shebang, 1, "It can't be sent like this: " + why + ".");
            return;
        }

        if (d.id != m_id)
        {
            add(Kind::Shebang, 1,
                "The first line names " + program + ", but the script is set to run as " + name() + ".");
            return;
        }

        if (ScriptLanguages::shebangHasOptions(m_body))
        {
            add(Kind::Shebang, 1,
                "The options on the first line are not used: agents run " + name() +
                    " with their own fixed arguments. Set them in the script (such as set -e).");
        }
    }

    void platformsWithout(const std::vector<std::string>& platforms)
    {
        if (!m_def)
        {
            return;
        }

        static const std::pair<const char*, const char*> names[] =
        {
            {
                "macos",
                "macOS"
            },
            {
                "linux",
                "Linux"
            },
            {
                "windows",
                "Windows"
            },
            {
                "haiku",
                "Haiku"
            }
        };

        for (const auto& [os, label] : names)
        {
            const bool chosen = std::any_of(platforms.begin(), platforms.end(),
                                            [os = std::string(os)](const std::string& p)
                                            {
                                                return p.substr(0, p.find('-')) == os;
                                            });
            if (chosen && !m_def->runsOn(os))
            {
                add(Kind::Platform, 0,
                    "Machines with " + std::string(label) + " can't run " + name() + " (it runs on " +
                        m_def->platformNames() + ").");
            }
        }
    }

    void line(std::string_view text, int number, std::size_t most)
    {
        if (const std::string what = hiddenIn(text); !what.empty() && m_hidden++ < most)
        {
            add(Kind::Hidden, number, "Line " + std::to_string(number) + " has " + what + ".");
        }

        if (m_id == "node" && (text.substr(0, 7) == "import " || text.substr(0, 7) == "export ") && m_module++ == 0)
        {
            add(Kind::Module, number,
                "Line " + std::to_string(number) +
                    " uses import or export. Scripts run as CommonJS: use require() instead.");
        }

        if (ScriptLint::looksSecret(text) && m_secret++ < most)
        {
            add(Kind::Secret, number,
                "Line " + std::to_string(number) +
                    " looks like it holds a password or token. Every machine it is for can read it.");
        }
    }

    std::string_view m_id;
    const ScriptLanguageDef* m_def;
    std::string_view m_body;
    std::vector<ScriptWarning>* m_out;
    std::size_t m_hidden = 0, m_module = 0, m_secret = 0;
};

} // namespace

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
