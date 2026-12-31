#include "WindowsProcesses.h"
#include "../EnvBlock.h"
#include "../WinChild.h"
#include "../WinProgram.h"
#include "../WinSuspender.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <windows.h>
#include <shellapi.h>
#include <system_error>

namespace updraft::base
{

Process::Outcome WindowsProcesses::run(const std::string& program, const std::vector<std::string>& args,
                                       const Process::Options& options) const
{
    if (!options.input.empty())
    {
        Process::Outcome none;
        none.error = "cannot start " + program + ": it can't be given an input here";

        return none;
    }

    return WinChild(options).run(program, args);
}

bool WindowsProcesses::startDetached(const std::string& program, const std::vector<std::string>& args,
                                     const std::string& workingDir, const Environment* envVars,
                                     const std::string& /*logFile*/, std::string* err) const
{
    EnvBlock env(envVars);
    std::vector<std::string> argv{ WinProgram::native(program) };

    argv.insert(argv.end(), args.begin(), args.end());

    const std::string line = Process::windowsCommandLine(argv);
    std::wstring wideLine = Fs::path(line).wstring();
    const std::wstring wideDir = Fs::path(workingDir).wstring();
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};

    if (argv.front().empty() ||
        !CreateProcessW(nullptr, wideLine.data(), nullptr, nullptr, FALSE,
                        DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP | CREATE_UNICODE_ENVIRONMENT, env.windows(),
                        wideDir.empty() ? nullptr : wideDir.c_str(), &si, &pi))
    {
        if (err)
        {
            *err = "cannot start " + program + " (error " + std::to_string(GetLastError()) + ")";
        }

        return false;
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

std::int64_t WindowsProcesses::ownPid() const
{
    return std::int64_t(GetCurrentProcessId());
}

bool WindowsProcesses::isAlive(std::int64_t pid) const
{
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));

    if (!h)
    {
        return false;
    }

    DWORD code = 0;
    const bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;

    CloseHandle(h);
    return alive;
}

std::vector<std::string> WindowsProcesses::arguments(int /*argc*/, char** /*argv*/) const
{
    int n = 0;
    LPWSTR* argvW = CommandLineToArgvW(GetCommandLineW(), &n);
    std::vector<std::string> out;

    for (int i = 1; argvW && i < n; ++i)
    {
        out.push_back(Text::fromWide(argvW[i]));
    }

    if (argvW)
    {
        LocalFree(argvW);
    }

    return out;
}

bool WindowsProcesses::isExecutable(const std::filesystem::path& file) const
{
    std::error_code ec;

    return Fs::ownerCanExecute(file, std::filesystem::status(file, ec));
}

bool WindowsProcesses::canPause() const
{
    return WinSuspender::available();
}

// A bare "cmd" is cmd.exe (or .com, .bat, .cmd), as CreateProcess and the shell find it.
std::vector<std::filesystem::path> WindowsProcesses::candidates(const std::filesystem::path& p) const
{
    if (p.has_extension())
    {
        return { p };
    }

    std::vector<std::filesystem::path> out;

    for (const char* ext : { ".exe", ".com", ".bat", ".cmd" })
    {
        out.push_back(std::filesystem::path(p).concat(ext));
    }

    return out;
}

} // namespace updraft::base
