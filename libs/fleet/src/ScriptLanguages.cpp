#include "updraft/fleet/ScriptLanguages.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Text;
using Def = ScriptLanguageDef;

namespace
{

constexpr std::string_view kBom = "\xEF\xBB\xBF";

std::vector<Def> makeTable()
{
    const std::vector<std::string> unix{ "macos", "linux", "haiku" },
        everywhere{ "macos", "linux", "windows", "haiku" }, windows{ "windows" };
    const std::vector<std::string> shells{ "macos", "linux", "haiku", "macosx" }, batch{ "windows", "windows9x" },
        apple{ "macos", "macosx", "macos9" }; // the last ones: docs/old-systems.md
    const auto Lf = Def::Eol::Lf, Crlf = Def::Eol::Crlf;
    // None of them reads a profile, an rc file or an options variable (the agent also scrubs the environment).
    return
    {
        { "sh", "Shell (sh)", { "sh" }, { "sh" }, shells, "sh", "", {}, {}, "script.sh", Lf, false, "no-sh", "", "#" },
        {
            "bash",
            "Bash",
            { "bash" },
            { "bash" },
            shells,
            "bash",
            "",
            {},
            { "--noprofile", "--norc" },
            "script.sh",
            Lf,
            false,
            "no-bash",
            "",
            "#"
        },
        {
            "zsh",
            "Zsh",
            { "zsh" },
            { "zsh" },
            shells,
            "zsh",
            "",
            {},
            { "-f" },
            "script.zsh",
            Lf,
            false,
            "no-zsh",
            "",
            "#"
        },
        // Windows PowerShell 5.1 reads a file without a byte order mark as ANSI, so its scripts are written with one.
        { "powershell",
          "Windows PowerShell",
          { "ps1" },
          { "powershell" },
          windows,
          "powershell",
          "",
          { { "SystemRoot", "System32/WindowsPowerShell/v1.0" } },
          { "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File" },
          "script.ps1",
          Lf,
          true,
          "no-powershell",
          "",
          "#" },
        {
            "pwsh",
            "PowerShell 7",
            { "ps1" },
            { "pwsh" },
            everywhere,
            "pwsh",
            "",
            { { "ProgramFiles", "PowerShell/7" } },
            { "-NoProfile", "-NonInteractive", "-File" },
            "script.ps1",
            Lf,
            true,
            "no-pwsh",
            "",
            "#"
        },
        {
            "cmd",
            "Windows batch (cmd)",
            { "cmd", "bat" },
            {},
            batch,
            "cmd",
            "",
            {},
            { "/d", "/c" },
            "script.cmd",
            Crlf,
            false,
            "no-cmd",
            "",
            "REM"
        },
        {
            "python3",
            "Python 3",
            { "py" },
            { "python3", "python" },
            everywhere,
            "python3",
            "python",
            { { "ProgramFiles", "Python3*" } },
            { "-I" },
            "script.py",
            Lf,
            false,
            "no-python",
            "",
            "#"
        },
        // Perl and Ruby are not looked for on Windows: their installers use C:\Strawberry and C:\Ruby…, folders other users may write to.
        { "perl",
          "Perl",
          { "pl" },
          { "perl", "perl5" },
          unix,
          "perl",
          "",
          {},
          { "-f" },
          "script.pl",
          Lf,
          false,
          "no-perl",
          "perl",
          "#" },
        {
            "ruby",
            "Ruby",
            { "rb" },
            { "ruby", "ruby2", "ruby3" },
            unix,
            "ruby",
            "",
            {},
            { "--disable=rubyopt" },
            "script.rb",
            Lf,
            false,
            "no-ruby",
            "ruby",
            "#"
        },
        // .cjs: always CommonJS, whatever a package.json in a folder above says.
        { "node",
          "JavaScript (Node.js)",
          { "js", "cjs" },
          { "node", "nodejs" },
          everywhere,
          "node",
          "",
          { { "ProgramFiles", "nodejs" } },
          {},
          "script.cjs",
          Lf,
          false,
          "no-node",
          "",
          "//" },
        {
            "osascript",
            "AppleScript",
            { "applescript" },
            { "osascript" },
            apple,
            "osascript",
            "",
            {},
            {},
            "script.applescript",
            Lf,
            false,
            "no-applescript",
            "",
            "--"
        },
    };
}

struct PlatformName
{
    const char *id, *name;
};

const PlatformName kPlatforms[] =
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
    },
    {
        "windows9x",
        "Windows 3.1 to 8.1 (old client)"
    },
    {
        "macosx",
        "old Mac OS X"
    },
    {
        "macos9",
        "Mac OS 9"
    }
};

std::string_view firstLine(std::string_view body)
{
    if (body.substr(0, kBom.size()) == kBom)
    {
        body.remove_prefix(kBom.size());
    }

    return body.substr(0, body.find_first_of("\r\n"));
}

std::vector<std::string> words(std::string_view s)
{
    std::vector<std::string> out;
    std::string w;

    for (const char c : s)
    {
        if (c != ' ' && c != '\t')
        {
            w += c;
            continue;
        }

        if (!w.empty())
        {
            out.push_back(std::move(w));
        }

        w.clear();
    }

    if (!w.empty())
    {
        out.push_back(std::move(w));
    }

    return out;
}

std::string baseName(const std::string& path)
{
    return path.substr(path.find_last_of("/\\") + 1);
}

// The words of the #! line from the program on, with "env" and its options taken off; empty without a #! line.
std::vector<std::string> shebangWords(std::string_view body)
{
    const std::string_view line = firstLine(body);

    if (line.substr(0, 2) != "#!")
    {
        return {};
    }

    std::vector<std::string> w = words(line.substr(2));

    if (w.empty() || baseName(w[0]) != "env")
    {
        return w;
    }

    std::size_t i = 1;

    while (i < w.size() && (w[i][0] == '-' || w[i].find('=') != std::string::npos))
    {
        ++i;
    }

    return { w.begin() + std::ptrdiff_t(std::min(i, w.size())), w.end() };
}

// "python3.12" -> "python3", "bash.exe" -> "bash"
std::string withoutMinorVersion(std::string name)
{
    name = Text::lower(name);

    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".exe") == 0)
    {
        name.resize(name.size() - 4);
    }

    for (std::size_t dot = name.rfind('.'); dot != std::string::npos && dot > 0; dot = name.rfind('.'))
    {
        const std::string tail = name.substr(dot + 1);
        if (tail.empty() || !std::all_of(tail.begin(), tail.end(),
                                         [](char c)
                                         {
                                             return c >= '0' && c <= '9';
                                         }))
        {
            break;
        }

        name.resize(dot);
    }

    return name;
}

bool has(const std::vector<std::string>& v, std::string_view x)
{
    return std::find(v.begin(), v.end(), x) != v.end();
}

std::string code(const std::string& s)
{
    return "`" + s + "`";
}

std::string codes(const std::vector<std::string>& items, const std::string& before = {})
{
    std::vector<std::string> out;

    for (const std::string& i : items)
    {
        out.push_back(code(before + i));
    }

    return out.empty() ? "-" : Text::join(out, ", ");
}

} // namespace

bool Def::runsOn(std::string_view os) const
{
    return has(platforms, os.substr(0, os.find('-')));
}

std::string Def::platformNames() const
{
    std::vector<std::string> out;

    for (const PlatformName& p : kPlatforms)
    {
        if (has(platforms, p.id))
        {
            out.push_back(p.name);
        }
    }

    return Text::join(out, ", ");
}

const std::vector<Def>& ScriptLanguages::all()
{
    static const std::vector<Def> table = makeTable();
    return table;
}

const Def* ScriptLanguages::find(std::string_view id)
{
    for (const Def& d : all())
    {
        if (d.id == id)
        {
            return &d;
        }
    }

    return nullptr;
}

const std::vector<std::string>& ScriptLanguages::ids()
{
    static const std::vector<std::string> names = []
    {
        std::vector<std::string> out;

        for (const Def& d : all())
        {
            out.push_back(d.id);
        }

        return out;
    }();
    return names;
}

std::string ScriptLanguages::displayName(std::string_view id)
{
    const Def* d = find(id);
    return d ? d->name : std::string(id);
}

std::string ScriptLanguages::Detected::reason() const
{
    switch (by)
    {
    case By::Shebang:
        return "its first line names " + what;
    case By::Extension:
        return "it ends in ." + what;
    case By::UnknownShebang:
        return "its first line names " + what + ", which is not a language Updraft runs";
    case By::UnknownExtension:
        return "." + what + " is not the extension of a language Updraft runs";
    case By::Nothing:
        break;
    }

    return "it has no #! line and no extension";
}

ScriptLanguages::Detected ScriptLanguages::detect(std::string_view fileName, std::string_view body)
{
    using By = Detected::By;

    if (const std::string program = shebangProgram(body); !program.empty())
    {
        for (const Def& d : all())
        {
            if (has(d.shebangs, withoutMinorVersion(program)))
            {
                return { d.id, By::Shebang, program };
            }
        }

        return { {}, By::UnknownShebang, program };
    }

    const std::string name = baseName(std::string(fileName));
    const std::size_t dot = name.rfind('.');

    if (dot == std::string::npos || dot == 0 || dot + 1 == name.size())
    {
        return {};
    }

    const std::string ext = Text::lower(name.substr(dot + 1));

    for (const Def& d : all())
    {
        if (has(d.extensions, ext))
        {
            return { d.id, By::Extension, ext };
        }
    }

    return { {}, By::UnknownExtension, ext };
}

std::string ScriptLanguages::shebangProgram(std::string_view body)
{
    const auto w = shebangWords(body);
    return w.empty() ? std::string() : baseName(w[0]);
}

bool ScriptLanguages::shebangHasOptions(std::string_view body)
{
    return shebangWords(body).size() > 1;
}

std::string ScriptLanguages::mismatch(std::string_view id, std::string_view body)
{
    const Def* d = find(id);

    const std::string_view line = firstLine(body);
    if (!d || d->shebangWord.empty() || line.substr(0, 2) != "#!" ||
        line.find(d->shebangWord) != std::string_view::npos)
    {
        return {};
    }

    return "the first line of a " + d->name + " script must name " + d->shebangWord + " or be left out (" +
           d->shebangWord + " would not run it itself)";
}

std::string ScriptLanguages::withoutBom(std::string_view body)
{
    return std::string(body.substr(0, kBom.size()) == kBom ? body.substr(kBom.size()) : body);
}

std::string ScriptLanguages::fileBytes(std::string_view id, std::string_view body)
{
    const Def* d = find(id);
    const bool add = d && d->utf8Bom && body.substr(0, kBom.size()) != kBom;
    return (add ? std::string(kBom) : std::string()) + std::string(body);
}

std::string ScriptLanguages::markdown()
{
    std::string out =
        "| `interpreter` | Language | Extensions | `#!` names | Runs on | Run as | New files | Refused as |\n|---|---|---|---|---|---|---|---|\n";

    for (const Def& d : all())
    {
        const std::string args = Text::join(d.before, " ");
        out += "| " + code(d.id) + " | " + d.name + " | " + codes(d.extensions, ".") + " | " + codes(d.shebangs) +
               " | " + d.platformNames() + " | " +
               code(d.program + (args.empty() ? "" : " " + args) + " " + d.fileName) + " | " +
               (d.eol == Def::Eol::Crlf ? "CRLF" : "LF") + (d.utf8Bom ? ", agent adds a UTF-8 BOM" : "") + " | " +
               code(d.missingCode) + " |\n";
    }

    return out;
}

} // namespace updraft::fleet
