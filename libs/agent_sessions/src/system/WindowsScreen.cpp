#include "WindowsScreen.h"
#include "updraft/agent_sessions/SessionHelper.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "../Handle.h"

#include <windows.h>
#include <userenv.h>
#include <wtsapi32.h>
#include <filesystem>
#include <vector>

namespace updraft::agent
{

namespace
{

using base::Fs;
using base::Process;

}

std::string WindowsScreen::failed(const char* what)
{
    return std::string(what) + " (error " + std::to_string(GetLastError()) + ")";
}

// This process's environment with the pass in it, sorted as Windows wants it.
std::wstring WindowsScreen::environmentWith(const std::wstring& more)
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

bool WindowsScreen::holds(const ipc::Peer& peer) const
{
    const DWORD active = WTSGetActiveConsoleSessionId();

    return peer.known && active != 0xFFFFFFFF && peer.session == std::int64_t(active);
}

// As the service (SYSTEM), with the token of whoever is logged in at the screen, on their desktop and with their own
// environment.
std::string WindowsScreen::startFor(const std::string& program, const std::vector<std::string>& args) const
{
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

// The service's own token, moved to the session at the screen.
std::string WindowsScreen::startHelper(const std::string& ipcName, const std::string& pass) const
{
    const std::string exe = SessionHelper::program(Process::executableDir());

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

// As the person signed in, whose screen it is; if that can't be, their session leaves the screen, which shuts it as
// well.
void WindowsScreen::lock() const
{
    wchar_t system[MAX_PATH] = {};

    GetSystemDirectoryW(system, MAX_PATH);

    const std::string rundll = Fs::utf8(std::filesystem::path(system) / L"rundll32.exe");
    if (!startFor(rundll, { "user32.dll,LockWorkStation" }).empty())
    {
        WTSDisconnectSession(WTS_CURRENT_SERVER_HANDLE, WTSGetActiveConsoleSessionId(), FALSE);
    }
}

// At the sign-in screen there is a console session, but it has no user. A locked one keeps its user.
bool WindowsScreen::nobody() const
{
    const DWORD active = WTSGetActiveConsoleSessionId();

    if (active == 0xFFFFFFFF)
    {
        return false; // one is being attached or taken away
    }

    LPWSTR name = nullptr;

    DWORD bytes = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, active, WTSUserName, &name, &bytes))
    {
        return false;
    }

    const bool none = !name || *name == L'\0';

    WTSFreeMemory(name);
    return none;
}

// Windows presses it for a service only while its policy says so, and that is as it was again right afterwards.
std::string WindowsScreen::pressAttention() const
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

} // namespace updraft::agent
