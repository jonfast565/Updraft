#include "WinPlace.h"

#include "RegKey.h"
#include "SystemDll.h"

namespace updraft::plain_setup
{

using win9x::SystemDll;

namespace
{

constexpr WORD kIntel32 = 0x14c;
constexpr WORD kIntel64 = 0x8664;
constexpr WORD kArm64 = 0xaa64;

using IsWow = BOOL WINAPI(HANDLE, BOOL*);
using IsWow2 = BOOL WINAPI(HANDLE, USHORT*, USHORT*);

}

WORD WinPlace::processor()
{
    USHORT ours = 0;
    USHORT computer = 0;
    if (const auto ask = SystemDll::find<IsWow2>("kernel32.dll", "IsWow64Process2");
        ask && ask(GetCurrentProcess(), &ours, &computer))
    {
        return computer;
    }

    BOOL isOn64 = FALSE;
    const auto ask = SystemDll::find<IsWow>("kernel32.dll", "IsWow64Process");

    return ask && ask(GetCurrentProcess(), &isOn64) && isOn64 ? kIntel64 : kIntel32;
}

bool WinPlace::is64(const std::string& system)
{
    return system.ends_with("-x64") || system.ends_with("-arm64");
}

std::string WinPlace::refusal(const std::string& system)
{
    constexpr int kWindows11 = 22000;
    const DWORD version = GetVersion();
    const WORD computer = processor();

    if ((version & 0xff) < 4)
    {
        return "This needs Windows 95 or later.";
    }

    if (!system.starts_with("windows"))
    {
        return "This is not for Windows.";
    }

    if (system.ends_with("-arm64"))
    {
        return computer == kArm64 ? "" : "This is for a computer with an Arm processor.";
    }

    if (!system.ends_with("-x64") || computer == kIntel64)
    {
        return {};
    }

    if (computer == kIntel32)
    {
        return "This needs a 64-bit Windows.";
    }

    return int(version >> 16) >= kWindows11 ? "" : "On this computer it needs Windows 11.";
}

bool WinPlace::isAdministrator()
{
    using Create =
        BOOL WINAPI(PSID_IDENTIFIER_AUTHORITY, BYTE, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, PSID*);
    using IsMember = BOOL WINAPI(HANDLE, PSID, BOOL*);

    if (GetVersion() & 0x80000000)
    {
        return true; // Windows 95 has no such thing
    }

    const auto create = SystemDll::find<Create>("advapi32.dll", "AllocateAndInitializeSid");
    const auto check = SystemDll::find<IsMember>("advapi32.dll", "CheckTokenMembership"); // from Windows 2000 on
    const auto drop = SystemDll::find<decltype(::FreeSid)>("advapi32.dll", "FreeSid");
    SID_IDENTIFIER_AUTHORITY nt = { SECURITY_NT_AUTHORITY };
    PSID administrators = nullptr;
    BOOL is = FALSE;

    if (!check || !create || !drop)
    {
        return true; // the disk and the registry say it then
    }

    if (create(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &administrators))
    {
        check(nullptr, administrators, &is);
        drop(administrators);
    }

    return is != FALSE;
}

REGSAM WinPlace::view(const SetupList& list)
{
    constexpr REGSAM kWhole = 0x0100; // KEY_WOW64_64KEY

    return is64(list.system) ? kWhole : 0;
}

std::string WinPlace::folder(const SetupList& list)
{
    if (!list.folder.starts_with(SetupList::kProgramFiles))
    {
        return list.folder;
    }

    // Not from an environment variable: anybody can set those for this program
    const RegKey key(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion", KEY_READ | view(list));
    const std::string programs = key.text("ProgramFilesDir");

    return (programs.empty() ? "C:\\Program Files" : programs) + list.folder.substr(SetupList::kProgramFiles.size());
}

} // namespace updraft::plain_setup
