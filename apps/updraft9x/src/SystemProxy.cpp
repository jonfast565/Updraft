#include "SystemProxy.h"

#include "SystemDll.h"

namespace updraft::win9x
{

std::string SystemProxy::text(HKEY key, const char* name)
{
    static const auto query = SystemDll::find<decltype(::RegQueryValueExA)>("advapi32.dll", "RegQueryValueExA");
    char out[2048];
    DWORD size = sizeof out - 1;

    DWORD type = 0;
    if (!query || query(key, name, nullptr, &type, reinterpret_cast<BYTE*>(out), &size) != ERROR_SUCCESS ||
        type != REG_SZ)
    {
        return {};
    }

    out[size] = 0;
    return out; // up to the first zero
}

legacy::ProxySettings SystemProxy::read()
{
    const auto open = SystemDll::find<decltype(::RegOpenKeyExA)>("advapi32.dll", "RegOpenKeyExA");
    const auto query = SystemDll::find<decltype(::RegQueryValueExA)>("advapi32.dll", "RegQueryValueExA");
    const auto close = SystemDll::find<decltype(::RegCloseKey)>("advapi32.dll", "RegCloseKey");
    HKEY key = nullptr;

    if (!open || !query || !close ||
        open(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings", 0, KEY_READ, &key) !=
            ERROR_SUCCESS)
    {
        return {};
    }

    // Internet Explorer 3 wrote it as four bytes of binary
    DWORD on = 0;
    DWORD size = sizeof on;
    const bool enabled =
        query(key, "ProxyEnable", nullptr, nullptr, reinterpret_cast<BYTE*>(&on), &size) == ERROR_SUCCESS && on != 0;
    const auto settings = enabled
                              ? legacy::ProxySettings::fromWindows(text(key, "ProxyServer"), text(key, "ProxyOverride"))
                              : legacy::ProxySettings{};

    close(key);
    return settings;
}

} // namespace updraft::win9x
