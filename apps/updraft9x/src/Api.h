// +--------------------------------------------------------------------------------------------------+
// | File:        Api.h                                                                               |
// | Description: The registry's functions, looked up once.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>

namespace updraft::win9x
{

// The registry's functions, looked up once.
class Api
{
public:
    static const Api& get()
    {
        static const Api api;

        return api;
    }

    explicit operator bool() const { return m_ok; }

    decltype(::RegOpenKeyExA)* open = nullptr;
    decltype(::RegCreateKeyExA)* create = nullptr;
    decltype(::RegCloseKey)* close = nullptr;
    decltype(::RegQueryValueExA)* query = nullptr;
    decltype(::RegSetValueExA)* set = nullptr;
    decltype(::RegDeleteValueA)* deleteValue = nullptr;
    decltype(::RegDeleteKeyA)* deleteKey = nullptr;
    decltype(::RegEnumValueA)* value = nullptr;
    decltype(::RegEnumKeyExA)* key = nullptr;

private:
    Api();

    bool m_ok = false;
};

} // namespace updraft::win9x
