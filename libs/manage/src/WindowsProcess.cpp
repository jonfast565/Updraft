#include "WindowsProcess.h"

#include "Handle.h"
#ifdef _WIN32
#include "updraft/base/Text.h"
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <winternl.h>
#include <vector>
#endif

namespace updraft::manage
{

#ifdef _WIN32
bool WindowsProcess::times(HANDLE h, std::uint64_t* started, std::uint64_t* cpuMs)
{
    FILETIME made{};
    FILETIME ended{};
    FILETIME kernel{};
    FILETIME user{};

    if (!GetProcessTimes(h, &made, &ended, &kernel, &user))
    {
        return false;
    }

    *started = number(made);
    *cpuMs = (number(kernel) + number(user)) / 10000;

    return true;
}

std::string WindowsProcess::user(HANDLE h)
{
    HANDLE raw = nullptr;

    if (!OpenProcessToken(h, TOKEN_QUERY, &raw))
    {
        return {};
    }

    const Handle token(raw);
    std::vector<char> room(1024);

    DWORD size = 0;
    if (!GetTokenInformation(token.get(), TokenUser, room.data(), DWORD(room.size()), &size))
    {
        return {};
    }

    wchar_t name[256];
    wchar_t domain[256];
    DWORD nameSize = 256;
    DWORD domainSize = 256;
    SID_NAME_USE use{};
    const PSID sid = reinterpret_cast<TOKEN_USER*>(room.data())->User.Sid;

    return LookupAccountSidW(nullptr, sid, name, &nameSize, domain, &domainSize, &use) ? base::Text::fromWide(name)
                                                                                       : std::string();
}

std::string WindowsProcess::command(HANDLE h)
{
    using Query = NTSTATUS(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    static const auto query = reinterpret_cast<Query>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess")));
    constexpr ULONG kCommandLine = 60;
    std::vector<char> room(70 * 1024);

    ULONG size = 0;
    if (!query || query(h, kCommandLine, room.data(), ULONG(room.size()), &size) < 0)
    {
        return {};
    }

    const auto* s = reinterpret_cast<const UNICODE_STRING*>(room.data());

    if (!s->Buffer)
    {
        return {};
    }

    return base::Text::fromUtf16(
        std::u16string_view(reinterpret_cast<const char16_t*>(s->Buffer), s->Length / sizeof(wchar_t)));
}

#endif

} // namespace updraft::manage
