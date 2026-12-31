#include "updraft/script_text/ScriptSyntax.h"

#include "Mode.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Text.h"
#include "updraft/script_text/ScriptLanguages.h"

#include <cctype>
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

}

// Only what a program needs to start: nothing that names files or options for the interpreter to load.
base::Environment ScriptSyntax::plainEnvironment(const std::string& os)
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

bool ScriptSyntax::hasWord(const std::string& lower, std::string_view word)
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

bool ScriptSyntax::hasMode(std::string_view interpreter)
{
    return modes().find(interpreter) != modes().end();
}

// PowerShell loads modules and assemblies while it parses `using module` and DSC configurations, so those are left
// alone.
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

std::string ScriptSyntax::programFor(std::string* id, const std::string& os)
{
    std::string program = ScriptLanguages::locate(*id, os);

    if (program.empty() && *id == "powershell")
    {
        *id = "pwsh";

        program = ScriptLanguages::locate(*id, os);
    } // its parser knows 5.1's syntax too

    return program;
}

void ScriptSyntax::judge(int exitCode, const std::string& output, const std::string& file, Result* result)
{
    result->state = exitCode == 0 ? State::Ok : State::Problems;
    result->text = Text::trimmed(Text::replaceAll(Text::sanitizeUtf8(output), file, "script"));

    if (result->state == State::Ok)
    {
        result->text.clear();
    }
}

ScriptSyntax::Result ScriptSyntax::check(std::string_view interpreter, std::string_view body,
                                         const std::function<bool()>& cancelled)
{
    Result result;
    result.text = whyNot(interpreter, body);

    if (!result.text.empty())
    {
        return result;
    }

    const std::string os = base::Platform::osName(base::Platform::currentOs());
    std::string id(interpreter);
    const std::string program = programFor(&id, os);

    if (program.empty())
    {
        result.text = ScriptLanguages::displayName(interpreter) + " is not installed on this computer.";
        return result;
    }

    result.checker = ScriptLanguages::displayName(id);

    const base::ScratchDir work;
    const std::string file = work.path() + "/" + ScriptLanguages::find(id)->fileName;
    const std::string helper = work.path() + "/parse.ps1";
    const Mode& mode = modes().find(id)->second;

    std::string why;
    const bool written =
        work.isValid() &&
        base::Fs::writeFileAtomic(file, ScriptLanguages::fileBytes(id, body), base::Fs::Access::Private, &why) &&
        (!mode.helper || base::Fs::writeFileAtomic(helper, mode.helper, base::Fs::Access::Private, &why));
    if (!written)
    {
        result.text = "No private folder to check it in. " + why;
        return result;
    }

    std::vector<std::string> args = mode.before;

    if (mode.helper)
    {
        args.push_back(helper);
    }

    args.push_back(file);

    base::Process::Options options;
    options.timeoutMs = 15000;
    options.maxOutput = 256 * 1024;
    options.workingDir = work.path();
    options.environment = plainEnvironment(os);
    options.cancelled = cancelled;
    options.processGroup = true;
    const auto otherResult = base::Process::run(program, args, options);

    if (!otherResult.started || otherResult.timedOut || otherResult.cancelled || otherResult.crashed)
    {
        result.text = "The check did not finish.";
        return result;
    }

    judge(otherResult.exitCode, otherResult.output, file, &result);
    return result;
}

} // namespace updraft::fleet
