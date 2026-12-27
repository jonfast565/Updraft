// +--------------------------------------------------------------------------------------------------+
// | File:        SystemProxy.h                                                                       |
// | Description: The proxy of the person at the computer, as in Internet Options.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/ProxySettings.h"

#include <string>
#include <windows.h>

namespace updraft::win9x
{

// The proxy of the person at the computer, as in Internet Options. A setup script there is only noticed: running one
// takes WinHTTP (NtWeb), which 95 to NT 4 do not have.
class SystemProxy
{
public:
    static legacy::ProxySettings read();

private:
    static std::string text(HKEY key, const char* name);
};

} // namespace updraft::win9x
