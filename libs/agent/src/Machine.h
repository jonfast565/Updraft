// +--------------------------------------------------------------------------------------------------+
// | File:        Machine.h                                                                           |
// | Description: Windows: reads numbers and short texts from HKEY_LOCAL_MACHINE in the 64-bit        |
// |              registry view.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef _WIN32
#include <chrono>
#include <initializer_list>
#include <string>
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemidl.h>
#include <wrl/client.h>
#include <netfw.h>
#endif
#include <cstdint>
#include <optional>

namespace updraft::agent
{

#ifdef _WIN32
// Windows: reads numbers and short texts from HKEY_LOCAL_MACHINE in the 64-bit registry view.
class Machine
{
public:
    static std::optional<std::int64_t> number(const wchar_t* key, const wchar_t* name)
    {
        DWORD value = 0;
        DWORD size = sizeof value;
        const LSTATUS status = RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY,
                                            nullptr, &value, &size);

        return status == ERROR_SUCCESS ? std::optional<std::int64_t>(value) : std::nullopt;
    }

    static std::string text(const wchar_t* key, const wchar_t* name); // short plain text, "" for anything else

    static LSTATUS keyStatus(const wchar_t* key);

    static LSTATUS valueStatus(const wchar_t* key, const wchar_t* name)
    {
        DWORD size = 0;

        return RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_ANY | RRF_SUBKEY_WOW6464KEY, nullptr, nullptr, &size);
    }
};

#endif

} // namespace updraft::agent
