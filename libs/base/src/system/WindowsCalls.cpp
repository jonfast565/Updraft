#include "WindowsCalls.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <windows.h>

namespace updraft::base
{

namespace
{

std::int64_t ticks(const FILETIME& t)
{
    return std::int64_t((std::uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime);
}

}

// RtlGetVersion: the real version (GetVersionEx answers what the manifest claims).
WinVersion WindowsCalls::winVersion()
{
    WinVersion version;
    using Fn = LONG(WINAPI*)(OSVERSIONINFOEXW*);
    const auto fn = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    OSVERSIONINFOEXW info{};
    info.dwOSVersionInfoSize = sizeof info;

    if (fn && fn(&info) == 0)
    {
        version =
        {
            info.dwMajorVersion, info.dwMinorVersion, info.dwBuildNumber, info.wProductType == VER_NT_WORKSTATION
        };
    }

    return version;
}

std::string WindowsCalls::registryString(const wchar_t* name)
{
    wchar_t buf[256] = {};

    DWORD size = sizeof buf;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, LR"(SOFTWARE\Microsoft\Windows NT\CurrentVersion)", name, RRF_RT_REG_SZ,
                     nullptr, buf, &size) != ERROR_SUCCESS)
    {
        return {};
    }

    return Text::fromWide(buf);
}

Arch WindowsCalls::arch() const
{
    SYSTEM_INFO si{};

    GetNativeSystemInfo(&si);

    switch (si.wProcessorArchitecture)
    {
    case PROCESSOR_ARCHITECTURE_AMD64:
        return Arch::X64;
    case PROCESSOR_ARCHITECTURE_ARM64:
        return Arch::Arm64;
    case PROCESSOR_ARCHITECTURE_INTEL:
        return Arch::X86;
    default:
        return Arch::Unknown;
    }
}

std::string WindowsCalls::machineId() const
{
    wchar_t buf[128] = {};

    DWORD size = sizeof buf;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid",
                     RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, buf, &size) != ERROR_SUCCESS)
    {
        return {};
    }

    std::u16string text(reinterpret_cast<const char16_t*>(buf));

    return Text::fromUtf16(text);
}

std::string WindowsCalls::hostName() const
{
    wchar_t buf[256] = {};
    DWORD n = 256;

    if (!GetComputerNameExW(ComputerNameDnsHostname, buf, &n))
    {
        return {};
    }

    return Text::fromUtf16(std::u16string(reinterpret_cast<const char16_t*>(buf), n));
}

std::string WindowsCalls::homeDir() const
{
    for (const std::string& h :
         { Platform::envValue("USERPROFILE"), Platform::envValue("HOMEDRIVE") + Platform::envValue("HOMEPATH") })
    {
        std::error_code ec;
        if (!h.empty() && std::filesystem::exists(Fs::path(h), ec))
        {
            return Platform::withoutTrailingSlash(Text::replaceAll(h, "\\", "/"));
        }
    }

    return "C:";
}

std::string WindowsCalls::tempDir() const
{
    std::error_code ec;
    const auto t = std::filesystem::temp_directory_path(ec); // GetTempPath2W / GetTempPathW

    return ec ? std::string("C:/Windows/Temp")
              : Platform::withoutTrailingSlash(Text::replaceAll(Fs::utf8(t), "\\", "/"));
}

bool WindowsCalls::variable(const std::string& name, std::string* value) const
{
    const wchar_t* v = _wgetenv(Fs::path(name).wstring().c_str());

    if (!v)
    {
        return false;
    }

    *value = Text::fromWide(v);

    return true;
}

std::string WindowsCalls::locale() const
{
    wchar_t buf[LOCALE_NAME_MAX_LENGTH];

    return GetUserDefaultLocaleName(buf, LOCALE_NAME_MAX_LENGTH) > 0 ? Text::fromWide(buf) : std::string();
}

const char* WindowsCalls::codename(const WinVersion& v)
{
    if (v.major != 10 || v.minor != 0)
    {
        return nullptr;
    }

    if (v.workstation)
    {
        return v.build >= 22000 ? "11" : "10";
    }

    if (v.build >= 26100)
    {
        return "Server 2025";
    }

    if (v.build >= 20348)
    {
        return "Server 2022";
    }

    if (v.build >= 17763)
    {
        return "Server 2019";
    }

    return "Server 2016";
}

std::string WindowsCalls::prettyName() const
{
    const WinVersion v = winVersion();
    const char* name = codename(v);

    if (!name)
    {
        return "Windows " + std::to_string(v.major) + "." + std::to_string(v.minor);
    }

    std::string out = "Windows " + std::string(name);

    // the "ReleaseId" key stopped changing after Windows 10 20H2 (build 19042)
    const std::string display = registryString(v.build >= 19042 ? L"DisplayVersion" : L"ReleaseId");
    if (!display.empty())
    {
        out += " Version " + display;
    }

    return out;
}

std::string WindowsCalls::kernelVersion() const
{
    const WinVersion v = winVersion();

    return std::to_string(v.major) + "." + std::to_string(v.minor) + "." + std::to_string(v.build);
}

SystemStats::CpuTimes WindowsCalls::cpuTimes() const
{
    FILETIME idle{};
    FILETIME kernel{};
    FILETIME user{};
    SystemStats::CpuTimes times;

    if (!GetSystemTimes(&idle, &kernel, &user))
    {
        return times;
    }

    times.total = std::uint64_t(ticks(kernel) + ticks(user)); // kernel time includes the idle time
    times.busy = times.total - std::uint64_t(ticks(idle));
    times.valid = times.total > 0;
    return times;
}

SystemStats::Space WindowsCalls::memory() const
{
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    SystemStats::Space space;

    if (!GlobalMemoryStatusEx(&m) || m.ullTotalPhys == 0)
    {
        return space;
    }

    space.totalBytes = std::int64_t(m.ullTotalPhys);
    space.usedBytes = std::int64_t(m.ullTotalPhys - std::min(m.ullAvailPhys, m.ullTotalPhys));
    return space;
}

SystemStats::Space WindowsCalls::disk(const std::string& dir) const
{
    SystemStats::Space space;
    std::filesystem::path existingParent = Fs::existingParent(dir);
    ULARGE_INTEGER freeToCaller{};
    ULARGE_INTEGER total{};
    ULARGE_INTEGER totalFree{};

    if (!GetDiskFreeSpaceExW(existingParent.c_str(), &freeToCaller, &total, &totalFree) || total.QuadPart == 0)
    {
        return space;
    }

    space.totalBytes = std::int64_t(total.QuadPart);
    space.usedBytes = std::int64_t(total.QuadPart - std::min(totalFree.QuadPart, total.QuadPart));
    return space;
}

std::filesystem::path WindowsCalls::programFile() const
{
    wchar_t buf[32768];
    const DWORD n = GetModuleFileNameW(nullptr, buf, DWORD(std::size(buf)));

    if (n == 0 || n >= std::size(buf))
    {
        return {};
    }

    return std::filesystem::path(std::wstring(buf, n));
}

} // namespace updraft::base
