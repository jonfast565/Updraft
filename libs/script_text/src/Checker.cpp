#include "Checker.h"

#include "HiddenChar.h"
#include "updraft/base/Text.h"
#include "updraft/script_text/ScriptLanguages.h"
#include "updraft/script_text/ScriptLint.h"

#include <algorithm>

namespace updraft::fleet
{

std::string Checker::hiddenIn(std::string_view line)
{
    for (const HiddenChar& h : kHidden)
    {
        if (base::Text::contains(line, h.utf8))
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

void Checker::run(const std::vector<std::string>& platforms, std::size_t most)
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

void Checker::lineEndings()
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

void Checker::shebang()
{
    const std::string program = ScriptLanguages::shebangProgram(m_body);

    if (program.empty())
    {
        return;
    }

    const auto languages = ScriptLanguages::detect({}, m_body);

    if (const std::string why = ScriptLanguages::mismatch(m_id, m_body); !why.empty())
    {
        add(Kind::Shebang, 1, "It can't be sent like this: " + why + ".");
        return;
    }

    if (languages.id != m_id)
    {
        add(Kind::Shebang, 1, "The first line names " + program + ", but the script is set to run as " + name() + ".");
        return;
    }

    if (ScriptLanguages::shebangHasOptions(m_body))
    {
        add(Kind::Shebang, 1,
            "The options on the first line are not used: agents run " + name() +
                " with their own fixed arguments. Set them in the script (such as set -e).");
    }
}

void Checker::platformsWithout(const std::vector<std::string>& platforms)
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
        auto hasSubstr = [os = std::string(os)](const std::string& p)
        {
            return p.substr(0, p.find('-')) == os;
        };

        const bool chosen = std::any_of(platforms.begin(), platforms.end(), std::move(hasSubstr));
        if (chosen && !m_def->runsOn(os))
        {
            add(Kind::Platform, 0,
                "Machines with " + std::string(label) + " can't run " + name() + " (it runs on " +
                    m_def->platformNames() + ").");
        }
    }
}

void Checker::line(std::string_view text, int number, std::size_t most)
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

} // namespace updraft::fleet
