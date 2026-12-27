// +--------------------------------------------------------------------------------------------------+
// | File:        CryptoApi.h                                                                         |
// | Description: For old Windows, fills a buffer with the system's random bytes, where the system    |
// |              has that call.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cpuid.h>
#include <windows.h>
#include <wincrypt.h>

namespace updraft::win9x
{

class CryptoApi
{
public:
    // Loaded by name: the first Windows 95 does not have it.
    static bool fill(void* to, DWORD size);
};

} // namespace updraft::win9x
