#include "WindowsVersion.h"

#include <windows.h>

namespace updraft::uds
{

std::string WindowsVersion::osVersion() const
{
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    const auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    OSVERSIONINFOW info{};
    info.dwOSVersionInfoSize = sizeof info;

    if (!fn || fn(&info) != 0)
    {
        return {};
    }

    return SystemProbe::format({ info.dwMajorVersion, info.dwMinorVersion, info.dwBuildNumber });
}

std::string WindowsVersion::productVersion() const
{
    const std::string version = osVersion();
    const SystemProbe::Segments s = SystemProbe::segments(version);

    return s.size() >= 3 && s[0] == 10 ? (s[2] >= 22000 ? "11" : "10") : version;
}

} // namespace updraft::uds
