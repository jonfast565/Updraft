#include "updraft/setup/Elevation.h"

#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <climits>

#if !defined(_WIN32)
#include <unistd.h>
#endif
#if defined(UPDRAFT_WINDOWS_SUPPORT) && defined(_WIN32)
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include "updraft/base/Fs.h"
#endif

namespace updraft::setup {

using base::Process;
using base::Text;

bool Elevation::isElevated()
{
#if !defined(_WIN32)
    return geteuid() == 0;
#elif defined(UPDRAFT_WINDOWS_SUPPORT)
    return IsUserAnAdmin() != FALSE;
#else
    return false;
#endif
}

std::vector<std::string> Elevation::childArguments(const std::vector<std::string> &args, const std::string &packageSha256)
{
    std::vector<std::string> full{"--elevated"};
    // the child re-checks its own copy against what the parent saw; an explicit --sha256 is kept as given
    const bool given = std::find(args.begin(), args.end(), "--sha256") != args.end();
    if (!packageSha256.empty() && !given) full.insert(full.end(), {"--sha256", packageSha256});
    for (const std::string &a : args)
        if (a != "--elevated") full.push_back(a);
    return full;
}

// Waits for the helper however long the user takes at the prompt.
bool Elevation::runHelper(const std::string &program, const std::vector<std::string> &args, bool forward, int *exitCode, std::string *output)
{
    Process::Options o;
    o.timeoutMs = INT_MAX;
    o.forwardOutput = forward;
    const Process::Outcome r = Process::run(program, args, o);
    if (output) *output = r.output;
    *exitCode = r.exitCode;
    return r.started && !r.crashed && !r.timedOut;
}

bool Elevation::relaunch(const std::vector<std::string> &args, int *exitCode, std::string *err)
{
    const std::string self = Process::executablePath();
#if defined(UPDRAFT_WINDOWS_SUPPORT) && defined(_WIN32)
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    const std::wstring file = base::Fs::path(self).wstring(), params = base::Fs::path(Process::windowsCommandLine(args)).wstring();
    sei.lpFile = file.c_str();
    sei.lpParameters = params.c_str();
    sei.nShow = SW_NORMAL;
    if (!ShellExecuteExW(&sei) || !sei.hProcess) { if (err) *err = "elevation was declined or failed"; return false; }
    WaitForSingleObject(sei.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(sei.hProcess, &code);
    CloseHandle(sei.hProcess);
    *exitCode = int(code);
    return true;
#elif defined(__APPLE__)
    std::string command = Text::shellQuote(self) + ' ';
    for (std::size_t i = 0; i < args.size(); ++i) command += (i ? " " : "") + Text::shellQuote(args[i]);
    std::string escaped;
    for (const char c : command) escaped += c == '\\' ? "\\\\" : c == '"' ? "\\\"" : std::string(1, c);
    const std::string script = "do shell script \"" + escaped + "\" with administrator privileges";
    std::string output;
    const bool finished = runHelper("osascript", {"-e", script}, false, exitCode, &output);
    if (!finished || (*exitCode != 0 && output.find("User canceled") != std::string::npos)) {
        if (err) *err = "elevation was declined";
        return false;
    }
    return true;
#elif !defined(_WIN32)
    const std::string pkexec = Process::findExecutable("pkexec");
    if (pkexec.empty()) { if (err) *err = "pkexec is not installed; re-run with sudo"; return false; }
    std::vector<std::string> full{self};
    full.insert(full.end(), args.begin(), args.end());
    runHelper(pkexec, full, true, exitCode, nullptr);
    if (*exitCode == 126 || *exitCode == 127) { if (err) *err = "elevation was declined"; return false; }
    return true;
#else
    (void)args; (void)exitCode;
    if (err) *err = "elevation is not available in this build (configure with -DUPDRAFT_WINDOWS_SUPPORT=ON)";
    return false;
#endif
}

} // namespace updraft::setup
