// +--------------------------------------------------------------------------------------------------+
// | File:        ProxyRules.h                                                                        |
// | Description: Decides which proxy, if any, an address goes through, and reads Windows' proxy and  |
// |              bypass lists.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"
#include "updraft/io/ProxyChoice.h"
#include "updraft/io/ProxySettings.h"

#include <string>
#include <string_view>
#include <utility>

namespace updraft::io
{

class UPDRAFT_IO_EXPORT ProxyRules
{
public:
    // The static decision for `url`: never a proxy for localhost or a loopback address, nor for an excluded host; else
    // the scheme's own proxy (http -> http, https -> https), then SOCKS, then (for http) the HTTPS proxy, as Qt orders
    // them. No proxy configured: direct.
    static ProxyChoice choose(const ProxySettings& settings, std::string_view url);
    static bool isLocal(std::string_view host); // localhost, localhost.*, 127/8, ::1
    static bool excluded(const ProxySettings& settings, std::string_view host);

    // Windows proxy and bypass strings ("http=h:3128;https=h:3129;socks=s:1080", or "h:8080" for all; bypass
    // "*.corp;10.0.0.0/8;<local>"), as WinHTTP gives them. Unknown schemes and bad ports are skipped, as in Qt.
    static ProxySettings fromWindows(std::string_view proxyList, std::string_view bypassList);

    static bool wildcardMatch(std::string_view pattern, std::string_view text); // * and ?, ASCII case-insensitive
    static bool inSubnet(std::string_view host, std::string_view subnet);       // false unless both parse
    static std::string hostOf(std::string_view url);                            // lower case, no brackets

private:
    static std::optional<std::pair<std::string, Proxy>> parseWindowsEntry(std::string_view entry);
    static std::vector<std::string_view> splitList(std::string_view s);
};

} // namespace updraft::io
