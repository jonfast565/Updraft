#include "Machine.h"

#ifdef _WIN32
#include <chrono>
#include <initializer_list>
#include <string>
#include <windows.h>
#include <netfw.h>
#endif

namespace updraft::agent
{

#ifdef _WIN32
std::string Machine::text(const wchar_t* key, const wchar_t* name)
{
    wchar_t value[64] = {};

    DWORD size = sizeof value;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, value, &size) !=
        ERROR_SUCCESS)
    {
        return {};
    }

    std::string out;

    for (const wchar_t* c = value; *c; ++c)
    {
        out += *c < 0x80 ? char(*c) : '?';
    }

    return out;
}

LSTATUS Machine::keyStatus(const wchar_t* key)
{
    HKEY otherKey = nullptr;
    const LSTATUS status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, key, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &otherKey);

    if (status == ERROR_SUCCESS)
    {
        RegCloseKey(otherKey);
    }

    return status;
}

#endif

} // namespace updraft::agent
