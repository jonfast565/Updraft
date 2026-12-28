#include "updraft/base/Elevated.h"

#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <climits>

#ifdef _WIN32
#include "updraft/base/Fs.h"
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#else
#include <unistd.h>
#endif

namespace updraft::base
{

namespace
{

constexpr const char* kDenied = "elevation was denied";

}

// Waits for the helper however long the person takes at the prompt.
Elevated::Result Elevated::helper(const std::string& program, const std::vector<std::string>& args, bool forward)
{
    Process::Options options;
    options.timeoutMs = INT_MAX;
    options.forwardOutput = forward;
    const Process::Outcome outcome = Process::run(program, args, options);
    Result out;
    out.ran = outcome.started && !outcome.crashed && !outcome.timedOut;
    out.exitCode = outcome.exitCode;
    out.output = outcome.output;
    out.why = out.ran ? "" : outcome.error;

    return out;
}

#ifdef _WIN32
bool Elevated::isElevated()
{
    return IsUserAnAdmin() != FALSE;
}

Elevated::Result Elevated::run(const std::string& program, const std::vector<std::string>& args, bool forward,
                               const std::string&)
{
    Result result;
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    const std::wstring file = Fs::path(program).wstring();
    const std::wstring params = Fs::path(Process::windowsCommandLine(args)).wstring();
    sei.lpFile = file.c_str();
    sei.lpParameters = params.c_str();
    sei.nShow = forward ? SW_NORMAL : SW_HIDE;

    if (!ShellExecuteExW(&sei) || !sei.hProcess)
    {
        result.denied = GetLastError() == ERROR_CANCELLED;
        result.why = "elevation was denied or failed";
        return result;
    }

    WaitForSingleObject(sei.hProcess, INFINITE);

    DWORD code = 1;

    GetExitCodeProcess(sei.hProcess, &code);
    CloseHandle(sei.hProcess);
    result.ran = true;
    result.exitCode = int(code);
    return result;
}
#else
bool Elevated::isElevated()
{
    return geteuid() == 0;
}

#ifdef __APPLE__
Elevated::Result Elevated::run(const std::string& program, const std::vector<std::string>& args, bool,
                               const std::string& prompt)
{
    const auto quoted = [](const std::string& s)
    {
        return '"' + Text::replaceAll(Text::replaceAll(s, "\\", "\\\\"), "\"", "\\\"") + '"';
    };

    std::string command = Text::shellQuote(program);

    for (const std::string& a : args)
    {
        command += ' ' + Text::shellQuote(a);
    }

    Result result =
        helper("/usr/bin/osascript",
               {
                   "-e", "do shell script " + quoted(command) + (prompt.empty() ? "" : " with prompt " + quoted(prompt)) +
                             " with administrator privileges"
               },
               false);

    // Its words are in the person's language; the number is not.
    result.denied = result.exitCode != 0 &&
                    (Text::contains(result.output, "(-128)") || Text::contains(result.output, "User canceled"));

    if (result.denied || !result.ran)
    {
        result.ran = false;
        result.why = kDenied;
    }

    return result;
}
#else
Elevated::Result Elevated::run(const std::string& program, const std::vector<std::string>& args, bool forward,
                               const std::string&)
{
    Result result;
    const std::string pkexec = Process::findExecutable("pkexec");

    if (pkexec.empty())
    {
        result.why = "pkexec is not installed; re-run with sudo";
        return result;
    }

    std::vector<std::string> full{ program };

    full.insert(full.end(), args.begin(), args.end());
    result = helper(pkexec, full, forward);
    result.denied = result.exitCode == 126 || result.exitCode == 127;

    if (result.denied)
    {
        result.ran = false;
        result.why = kDenied;
    }

    return result;
}
#endif
#endif

} // namespace updraft::base
