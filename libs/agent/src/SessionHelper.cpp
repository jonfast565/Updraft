#include "updraft/agent/SessionHelper.h"

#include "Handle.h"
#include "updraft/agent/SessionApp.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"

#ifdef _WIN32
#include <windows.h>
#include <wtsapi32.h>
#endif
#if !(defined(_WIN32)) && (defined(__APPLE__))
#include <sys/stat.h>
#include <unistd.h>
#endif
#include <filesystem>
#include <vector>

namespace updraft::agent
{

using base::Fs;
using base::Process;

std::string SessionHelper::program(const std::string& agentDir)
{
#if defined(_WIN32)
    const std::vector<std::string> ways{ "/updraft-desk.exe" };
#elif defined(__APPLE__)
    const std::vector<std::string> ways
    {
        "/../Updraft.app/Contents/MacOS/Updraft", "/../updraft/Updraft.app/Contents/MacOS/Updraft"
    }; // it has the system's permission; never one in /Applications, which others can change: this runs as root
#else
    const std::vector<std::string> ways{ "/updraft-desk", "/../updraft-desk/updraft-desk" };
#endif

    for (const std::string& way : ways)
    {
        if (const std::string clean = Fs::cleanPath(agentDir + way); !agentDir.empty() && Fs::existsAny(clean))
        {
            return clean;
        }
    }

    return {};
}

std::string SessionHelper::passFile(const std::string& ipcName)
{
    return ipcName + ".pass";
}

namespace
{

#ifdef _WIN32
std::string failed(const char* what)
{
    return std::string(what) + " (error " + std::to_string(GetLastError()) + ")";
}

// This process's environment with the pass in it, sorted as Windows wants it.
std::wstring environmentWith(const std::wstring& more)
{
    std::wstring out;
    bool placed = false;
    LPWCH all = GetEnvironmentStringsW();

    for (const wchar_t* p = all; p && *p; p += wcslen(p) + 1)
    {
        if (!placed && _wcsicmp(p, more.c_str()) > 0)
        {
            out += more + L'\0';
            placed = true;
        }

        out += std::wstring(p) + L'\0';
    }

    if (all)
    {
        FreeEnvironmentStringsW(all);
    }

    if (!placed)
    {
        out += more + L'\0';
    }

    return out + L'\0';
}

#endif

}

#ifdef _WIN32
// The service's own token, moved to the session at the screen.
std::string SessionHelper::start(const std::string& ipcName, const std::string& pass)
{
    const std::string exe = program(Process::executableDir());

    if (exe.empty())
    {
        return "updraft-desk is not installed beside the agent";
    }

    DWORD session = WTSGetActiveConsoleSessionId();
    Handle mine;
    Handle token;

    if (session == 0xFFFFFFFF)
    {
        return "there is no session at the screen just now";
    }

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &mine.h))
    {
        return failed("the service's token could not be read");
    }

    if (!DuplicateTokenEx(mine.h, TOKEN_ALL_ACCESS, nullptr, SecurityImpersonation, TokenPrimary, &token.h))
    {
        return failed("the service's token could not be copied");
    }

    if (!SetTokenInformation(token.h, TokenSessionId, &session, sizeof session))
    {
        return failed("the session at the screen could not be entered");
    }

    std::wstring line = Fs::path(Process::windowsCommandLine({ exe, "--socket", ipcName })).wstring();
    std::wstring desktop = L"winsta0\\default";
    std::wstring environment = environmentWith(Fs::path("UPDRAFT_DESK_PASS=" + pass).wstring());
    const std::wstring program = Fs::path(exe).make_preferred().wstring();
    const std::wstring dir = Fs::path(exe).parent_path().make_preferred().wstring();
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.lpDesktop = desktop.data();
    PROCESS_INFORMATION pi{};

    if (!CreateProcessAsUserW(token.h, program.c_str(), line.data(), nullptr, nullptr, FALSE,
                              CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, environment.data(), dir.c_str(), &si, &pi))
    {
        return failed("updraft-desk could not be started");
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return {};
}

// Windows presses it for a service only while its policy says so, and that is as it was again right afterwards.
std::string SessionHelper::pressAttention()
{
    constexpr const wchar_t* kKey = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System";
    constexpr const wchar_t* kValue = L"SoftwareSASGeneration";
    const HMODULE dll = LoadLibraryExW(L"sas.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto send =
        dll ? reinterpret_cast<VOID(WINAPI*)(BOOL)>(reinterpret_cast<void*>(GetProcAddress(dll, "SendSAS"))) : nullptr;

    if (!send)
    {
        return "this Windows does not have it";
    }

    HKEY key = nullptr;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kKey, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &key) != ERROR_SUCCESS)
    {
        return "its policy could not be read";
    }

    DWORD before = 0;
    DWORD size = sizeof before;
    const bool had =
        RegQueryValueExW(key, kValue, nullptr, nullptr, reinterpret_cast<BYTE*>(&before), &size) == ERROR_SUCCESS;
    const DWORD services = before | 1;
    const bool allowed = RegSetValueExW(key, kValue, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&services),
                                        sizeof services) == ERROR_SUCCESS;

    if (allowed)
    {
        send(FALSE);
    }

    if (had)
    {
        RegSetValueExW(key, kValue, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&before), sizeof before);
    }
    else
    {
        RegDeleteValueW(key, kValue);
    }

    RegCloseKey(key);
    return allowed ? std::string() : "its policy could not be set";
}

// As the person signed in, whose screen it is; if that can't be, their session leaves the screen, which shuts it as
// well.
void SessionHelper::lockScreen()
{
    wchar_t system[MAX_PATH] = {};

    GetSystemDirectoryW(system, MAX_PATH);

    const std::string rundll = Fs::utf8(std::filesystem::path(system) / L"rundll32.exe");
    if (!SessionApp::startFor(rundll, { "user32.dll,LockWorkStation" }).empty())
    {
        WTSDisconnectSession(WTS_CURRENT_SERVER_HANDLE, WTSGetActiveConsoleSessionId(), FALSE);
    }
}

std::string SessionHelper::prepare(const std::string&, bool)
{
    return {};
}

#endif

namespace
{

#if !(defined(_WIN32)) && (defined(__APPLE__))
constexpr const char* kPlist = "/Library/LaunchAgents/com.updraft.desk.plist";

// The person at the screen; 0 at the sign-in screen.
uid_t atScreen()
{
    struct stat st{};

    return ::stat("/dev/console", &st) == 0 ? st.st_uid : 0;
}

#endif

}

#if !(defined(_WIN32)) && (defined(__APPLE__))
// At the sign-in screen it is running already and waits for the file (prepare). In somebody's session `open` starts it,
// so that macOS takes it for the Updraft app, which has the permission.
std::string SessionHelper::start(const std::string& ipcName, const std::string& pass)
{
    const std::string exe = program(Process::executableDir());

    if (exe.empty())
    {
        return "the Updraft app is not installed beside the agent";
    }

    const uid_t uid = atScreen();
    const std::string file = passFile(ipcName);
    std::string why;

    ::unlink(file.c_str());

    if (!Fs::writeFileAtomic(file, pass, Fs::Access::Private, &why))
    {
        return why;
    }

    if (uid == 0)
    {
        return {};
    }

    if (::chown(file.c_str(), uid, gid_t(-1)) != 0)
    {
        return "the session's pass could not be handed over";
    }

    return SessionApp::startFor(Fs::cleanPath(exe + "/../../.."),
                                { "--unattended", "--socket", ipcName, "--pass-file", file });
}

std::string SessionHelper::pressAttention()
{
    return "only Windows has it";
}

void SessionHelper::lockScreen()
{
    const uid_t uid = atScreen();
    const std::string exe = program(Process::executableDir());

    if (uid == 0 || exe.empty())
    {
        return;
    }

    const std::string id = std::to_string(uid);
    std::string why;

    Process::startDetached("/bin/launchctl", { "asuser", id, "/usr/bin/sudo", "-u", "#" + id, exe, "--lock-screen" },
                           {}, &why);
}

std::string SessionHelper::prepare(const std::string& ipcName, bool on)
{
    const std::string exe = program(Process::executableDir());
    std::string why;

    ::unlink(passFile(ipcName).c_str());

    if (!on || exe.empty())
    {
        ::unlink(kPlist);
        return on ? "the Updraft app is not installed beside the agent" : "";
    }

    const auto escaped = [](const std::string& s)
    {
        std::string out;

        for (const char c : s)
        {
            out += c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : std::string(1, c);
        }

        return out;
    };

    std::string text =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\"><dict>\n<key>Label</key><string>com.updraft.desk</string>\n<key>ProgramArguments</key><array>";

    for (const std::string& a :
         {
             exe, std::string("--unattended"), std::string("--socket"), ipcName, std::string("--pass-file"),
             passFile(ipcName), std::string("--wait"), std::string("yes")
         })
    {
        text += "<string>" + escaped(a) + "</string>";
    }

    text +=
        "</array>\n<key>LimitLoadToSessionType</key><string>LoginWindow</string>\n<key>RunAtLoad</key><true/>\n<key>KeepAlive</key><true/>\n</dict></plist>\n";

    if (Fs::readFile(kPlist, 64 * 1024) == text)
    {
        return {};
    }

    return Fs::writeFileAtomic(kPlist, text, Fs::Access::KeepOrShared, &why) ? std::string() : why;
}

#endif
#if !(defined(_WIN32)) && !(defined(__APPLE__)) && (defined(__linux__))
std::string SessionHelper::start(const std::string& ipcName, const std::string& pass)
{
    const std::string exe = program(Process::executableDir());

    if (exe.empty())
    {
        return "updraft-desk is not installed beside the agent";
    }

    auto environment = base::Environment::system();

    environment.insert("UPDRAFT_DESK_PASS", pass);

    std::string why;

    return Process::startDetached(exe, { "--socket", ipcName }, {}, environment, &why) ? std::string() : why;
}

std::string SessionHelper::pressAttention()
{
    return "only Windows has it";
}

void SessionHelper::lockScreen()
{
    std::string why;

    Process::startDetached("loginctl", { "lock-sessions" }, {}, &why);
}

std::string SessionHelper::prepare(const std::string&, bool)
{
    return {};
}

#endif
#if !(defined(_WIN32)) && !(defined(__APPLE__)) && !(defined(__linux__))
std::string SessionHelper::start(const std::string&, const std::string&)
{
    return "not on this system";
}

std::string SessionHelper::pressAttention()
{
    return "not on this system";
}

void SessionHelper::lockScreen() {}

std::string SessionHelper::prepare(const std::string&, bool)
{
    return {};
}

#endif

} // namespace updraft::agent
