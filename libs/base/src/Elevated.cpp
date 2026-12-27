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
    Process::Options o;
    o.timeoutMs = INT_MAX;
    o.forwardOutput = forward;
    const Process::Outcome r = Process::run(program, args, o);
    Result out;
    out.ran = r.started && !r.crashed && !r.timedOut;
    out.exitCode = r.exitCode;
    out.output = r.output;
    out.why = out.ran ? "" : r.error;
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
    Result r;
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    const std::wstring file = Fs::path(program).wstring(),
                       params = Fs::path(Process::windowsCommandLine(args)).wstring();
    sei.lpFile = file.c_str();
    sei.lpParameters = params.c_str();
    sei.nShow = forward ? SW_NORMAL : SW_HIDE;

    if (!ShellExecuteExW(&sei) || !sei.hProcess)
    {
        r.denied = GetLastError() == ERROR_CANCELLED;
        r.why = "elevation was denied or failed";
        return r;
    }

    WaitForSingleObject(sei.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(sei.hProcess, &code);
    CloseHandle(sei.hProcess);
    r.ran = true;
    r.exitCode = int(code);
    return r;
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

    Result r =
        helper("/usr/bin/osascript",
               {
                   "-e", "do shell script " + quoted(command) + (prompt.empty() ? "" : " with prompt " + quoted(prompt)) +
                             " with administrator privileges"
               },
               false);
    // Its words are in the person's language; the number is not.
    r.denied = r.exitCode != 0 && (Text::contains(r.output, "(-128)") || Text::contains(r.output, "User canceled"));

    if (r.denied || !r.ran)
    {
        r.ran = false;
        r.why = kDenied;
    }

    return r;
}
#else
Elevated::Result Elevated::run(const std::string& program, const std::vector<std::string>& args, bool forward,
                               const std::string&)
{
    Result r;
    const std::string pkexec = Process::findExecutable("pkexec");

    if (pkexec.empty())
    {
        r.why = "pkexec is not installed; re-run with sudo";
        return r;
    }

    std::vector<std::string> full{ program };
    full.insert(full.end(), args.begin(), args.end());
    r = helper(pkexec, full, forward);
    r.denied = r.exitCode == 126 || r.exitCode == 127;

    if (r.denied)
    {
        r.ran = false;
        r.why = kDenied;
    }

    return r;
}
#endif
#endif

} // namespace updraft::base
