#include "updraft/agent_sessions/SessionApp.h"

#include "updraft/base/AppPaths.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/mac_apps/AppBundle.h"

#ifdef _WIN32
#include <windows.h>
#include <userenv.h>
#include <wtsapi32.h>
#elif defined(__APPLE__)
#include <sys/stat.h>
#endif

namespace updraft::agent
{

using base::AppPaths;
using base::Fs;
using base::Process;

std::string SessionApp::program(const std::string& agentDir)
{
#if defined(_WIN32)
    const std::vector<std::string> ways{ "/updraft.exe" };
#elif defined(__APPLE__)
    const std::vector<std::string> ways
    {
        "/../Updraft.app", "/../updraft/Updraft.app"
    }; // installed, and in a build folder
#else
    const std::vector<std::string> ways
    {
        "/../window/bin/updraft", "/updraft", "/../updraft/updraft"
    }; // from the package updraft-window (OwnParts)
#endif

#ifdef __APPLE__
    // Where Updraft Setup puts it, or whoever copied it
    const std::string home = base::Platform::homeDir();
    const std::vector<std::string> folders{ "/Applications", home + "/Applications" };
#else
    const std::vector<std::string> folders;
#endif

    for (const std::string& way : ways)
    {
        if (const std::string clean = Fs::cleanPath(agentDir + way); !agentDir.empty() && Fs::existsAny(clean))
        {
            return clean;
        }
    }

    for (const std::string& folder : folders)
    {
        const auto about = mac_apps::AppBundle::read(folder + "/Updraft.app");
        if (about && about->identifier == "com.updraft.app")
        {
            return folder + "/Updraft.app";
        }
    }

    return {};
}

std::string SessionApp::start(Scope scope, const std::string& ipcName)
{
    const std::string app = program(Process::executableDir());

    if (app.empty())
    {
        return "the Updraft app is not installed beside the agent";
    }

    std::vector<std::string> args;

    if (ipcName != AppPaths::ipcSocketName(scope))
    {
        args = { "--socket", ipcName };
    }

    if (scope == Scope::System)
    {
        return startFor(app, args);
    }

    std::string why; // an agent of one person's own runs in their session already
#ifdef __APPLE__
    std::vector<std::string> open{ "-g", app };

    if (!args.empty())
    {
        open.insert(open.end(), { "--args", args[0], args[1] });
    }

    return Process::startDetached("/usr/bin/open", open, {}, &why) ? std::string() : why;
#else
    return Process::startDetached(app, args, {}, &why) ? std::string() : why;
#endif
}

#if defined(_WIN32)

// As the service (SYSTEM), with the token of whoever is logged in at the screen, on their desktop and with their own
// environment.
std::string SessionApp::startFor(const std::string& program, const std::vector<std::string>& args)
{
    const auto failed = [](const char* what)
    {
        return std::string(what) + " (error " + std::to_string(GetLastError()) + ")";
    };

    const DWORD session = WTSGetActiveConsoleSessionId();
    HANDLE token = nullptr;

    if (session == 0xFFFFFFFF || !WTSQueryUserToken(session, &token))
    {
        return failed("no user to start the Updraft app for");
    }

    LPVOID environment = nullptr;

    if (!CreateEnvironmentBlock(&environment, token, FALSE))
    {
        environment = nullptr;
    }

    std::vector<std::string> words{ program };

    words.insert(words.end(), args.begin(), args.end());

    std::wstring line = Fs::path(Process::windowsCommandLine(words)).wstring();
    std::wstring desktop = L"winsta0\\default";
    const std::wstring exe = Fs::path(program).make_preferred().wstring();
    const std::wstring dir = Fs::path(program).parent_path().make_preferred().wstring();
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.lpDesktop = desktop.data();
    PROCESS_INFORMATION pi{};
    const DWORD flags = CREATE_NEW_PROCESS_GROUP | (environment ? CREATE_UNICODE_ENVIRONMENT : 0);
    const bool ok = environment && CreateProcessAsUserW(token, exe.c_str(), line.data(), nullptr, nullptr, FALSE, flags,
                                                        environment, dir.c_str(), &si, &pi);
    const std::string why = ok ? std::string() : failed("the Updraft app could not be started");

    if (ok)
    {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }

    if (environment)
    {
        DestroyEnvironmentBlock(environment);
    }

    CloseHandle(token);
    return why;
}

#elif defined(__APPLE__)

// launchctl puts the command into that person's login session, sudo makes it theirs, and `open` starts the app as if
// they had.
std::string SessionApp::startFor(const std::string& program, const std::vector<std::string>& args)
{
    struct stat st{};

    if (::stat("/dev/console", &st) != 0 || st.st_uid == 0)
    {
        return "nobody is logged in at the screen";
    }

    const std::string uid = std::to_string(st.st_uid);
    std::vector<std::string> all{ "asuser", uid, "/usr/bin/sudo", "-u", "#" + uid, "/usr/bin/open", "-g", program };

    if (!args.empty() && args[0] == "--unattended")
    {
        all.emplace_back("-n"); // beside the app that may be running
    }

    if (!args.empty())
    {
        all.emplace_back("--args");
        all.insert(all.end(), args.begin(), args.end());
    }

    std::string why;

    return Process::startDetached("/bin/launchctl", all, {}, &why) ? std::string() : why;
}

#elif defined(__linux__)

// By that person's own systemd, which knows their display: GNOME and KDE tell it at login.
std::string SessionApp::startFor(const std::string& program, const std::vector<std::string>& args)
{
    const auto seat = Fs::readFile("/run/systemd/seats/seat0", 64 * 1024);
    std::string uid;

    for (const std::string& line : base::Text::split(seat.value_or(std::string()), '\n'))
    {
        if (line.starts_with("ACTIVE_UID="))
        {
            uid = line.substr(11);
        }
    }

    if (uid.empty() || uid == "0" || uid.find_first_not_of("0123456789") != std::string::npos)
    {
        return "nobody is logged in at the screen";
    }

    std::vector<std::string> all{ "--machine=" + uid + "@.host", "--user", "--collect", "--quiet", "--", program };

    all.insert(all.end(), args.begin(), args.end());

    std::string why;

    return Process::startDetached("systemd-run", all, {}, &why) ? std::string() : why;
}

#else

std::string SessionApp::startFor(const std::string&, const std::vector<std::string>&)
{
    return "not on this system";
}

#endif

} // namespace updraft::agent
