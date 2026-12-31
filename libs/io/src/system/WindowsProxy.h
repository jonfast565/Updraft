// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsProxy.h                                                                      |
// | Description: Windows (untested): the user's Internet settings, or the machine's WinHTTP default  |
// |              for a service.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/ProxyChoice.h"

#include <optional>
#include <string>

namespace updraft::io
{

// Windows (untested): the user's Internet settings, or the machine's WinHTTP default for a service.
class WindowsProxy
{
public:
    static ProxyChoice forUrl(const std::string& url);

private:
    static std::wstring widen(const std::string& s);
    static std::optional<ProxyChoice> autoProxy(const std::string& url, bool autoDetect, const std::string& pacUrl);
};

} // namespace updraft::io
