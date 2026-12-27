#include "updraft/fleet/ScriptLint.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/ScriptLanguages.h"

#include <algorithm>
#include <map>

namespace updraft::fleet
{

using base::Text;

namespace
{

// Parses the file it is given and says what is wrong; it never invokes what it parsed.
const char* const kPowerShellParser = R"ps(param([string]$Path)
$tokens = $null
$errors = $null
[void][System.Management.Automation.Language.Parser]::ParseFile($Path, [ref]$tokens, [ref]$errors)
foreach ($e in $errors) { [Console]::Out.WriteLine(('line {0}: {1}' -f $e.Extent.StartLineNumber, $e.Message)) }
if ($errors.Count -gt 0) { exit 1 }
exit 0
)ps";

const char* const kPythonParser = "import ast,sys\n"
                                  "try:\n"
                                  "    ast.parse(open(sys.argv[1],'rb').read())\n"
                                  "except SyntaxError as e:\n"
                                  "    print('line %s: %s' % (e.lineno, e.msg)); sys.exit(1)\n"
                                  "except ValueError as e:\n"
                                  "    print(e); sys.exit(1)\n";

struct Mode
{
    std::vector<std::string> before; // the arguments before the file
    const char* helper = nullptr;    // a script of our own that parses the file, run in its place
};

const std::map<std::string, Mode, std::less<>>& modes()
{
    static const std::map<std::string, Mode, std::less<>> m =
    {
        {
            "sh",
            { { "-n" } }
        },
        {
            "bash",
            { { "--noprofile", "--norc", "-n" } }
        },
        {
            "zsh",
            { { "-f", "-n" } }
        },
        {
            "python3",
            { { "-I", "-c", kPythonParser } }
        },
        {
            "ruby",
            { { "--disable=rubyopt", "-c" } }
        },
        {
            "node",
            { { "--check" } }
        },
        {
            "powershell",
            { { "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File" }, kPowerShellParser }
        },
        {
            "pwsh",
            { { "-NoProfile", "-NonInteractive", "-File" }, kPowerShellParser }
        },
    };

    return m;
}

// Only what a program needs to start: nothing that names files or options for the interpreter to load.
base::Environment plainEnvironment(const std::string& os)
{
    const base::Environment sys = base::Environment::system();
    base::Environment env;

    for (const char* k :
    {
        "HOME", "TMPDIR", "SystemRoot", "windir", "SystemDrive", "ProgramFiles", "ProgramData", "TEMP", "TMP",
        "ComSpec", "PATHEXT", "USERPROFILE", "APPDATA", "LOCALAPPDATA"
    })
    {
        if (sys.contains(k))
        {
            env.insert(k, sys.value(k));
        }
    }

    env.insert("PATH", ScriptLanguages::systemPath(os));
    env.insert("LC_ALL", "C");
    env.insert("POWERSHELL_TELEMETRY_OPTOUT", "1");
    env.insert("POWERSHELL_UPDATECHECK", "Off");
    return env;
}

bool hasWord(const std::string& lower, std::string_view word)
{
    const auto letter = [&](std::size_t i)
    {
        return i < lower.size() && (std::isalnum(static_cast<unsigned char>(lower[i])) || lower[i] == '_');
    };

    for (std::size_t at = lower.find(word); at != std::string::npos; at = lower.find(word, at + 1))
    {
        if ((at == 0 || !letter(at - 1)) && !letter(at + word.size()))
        {
            return true;
        }
    }

    return false;
}

} // namespace

bool ScriptSyntax::hasMode(std::string_view interpreter)
{
    return modes().find(interpreter) != modes().end();
}

// PowerShell loads modules and assemblies while it parses `using module` and DSC configurations, so those are left alone.
std::string ScriptSyntax::whyNot(std::string_view interpreter, std::string_view body)
{
    if (!hasMode(interpreter))
    {
        return ScriptLanguages::displayName(interpreter) + " has no way to check a script without running part of it.";
    }

    if (interpreter != "powershell" && interpreter != "pwsh")
    {
        return {};
    }

    const std::string low = Text::lower(body);
    if (hasWord(low, "using") || hasWord(low, "configuration") || hasWord(low, "import-dscresource"))
    {
        return "PowerShell may load modules just to read a script with “using” or “configuration”, so it was not checked.";
    }

    return {};
}

ScriptSyntax::Result ScriptSyntax::check(std::string_view interpreter, std::string_view body,
                                         const std::function<bool()>& cancelled)
{
    Result r;
    r.text = whyNot(interpreter, body);

    if (!r.text.empty())
    {
        return r;
    }

    const std::string os = base::Platform::osName(base::Platform::currentOs());
    std::string id(interpreter), program = ScriptLanguages::locate(id, os);

    if (program.empty() && id == "powershell")
    {
        id = "pwsh";
        program = ScriptLanguages::locate(id, os);
    } // its parser knows 5.1's syntax too

    if (program.empty())
    {
        r.text = ScriptLanguages::displayName(interpreter) + " is not installed on this computer.";
        return r;
    }

    r.checker = ScriptLanguages::displayName(id);

    const base::ScratchDir work;
    const std::string file = work.path() + "/" + ScriptLanguages::find(id)->fileName,
                      helper = work.path() + "/parse.ps1";
    const Mode& mode = modes().find(id)->second;

    std::string why;
    const bool written =
        work.isValid() &&
        base::Fs::writeFileAtomic(file, ScriptLanguages::fileBytes(id, body), base::Fs::Access::Private, &why) &&
        (!mode.helper || base::Fs::writeFileAtomic(helper, mode.helper, base::Fs::Access::Private, &why));
    if (!written)
    {
        r.text = "No private folder to check it in. " + why;
        return r;
    }

    std::vector<std::string> args = mode.before;

    if (mode.helper)
    {
        args.push_back(helper);
    }

    args.push_back(file);
    base::Process::Options o;
    o.timeoutMs = 15000;
    o.maxOutput = 256 * 1024;
    o.workingDir = work.path();
    o.environment = plainEnvironment(os);
    o.cancelled = cancelled;
    o.processGroup = true;
    const auto p = base::Process::run(program, args, o);

    if (!p.started || p.timedOut || p.cancelled || p.crashed)
    {
        r.text = "The check did not finish.";
        return r;
    }

    r.state = p.exitCode == 0 ? State::Ok : State::Problems;
    r.text = Text::trimmed(Text::replaceAll(Text::sanitizeUtf8(p.output), file, "script"));

    if (r.state == State::Ok)
    {
        r.text.clear();
    }

    return r;
}

} // namespace updraft::fleet
