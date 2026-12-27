// +--------------------------------------------------------------------------------------------------+
// | File:        ProxySettings.h                                                                     |
// | Description: What a system's own settings say about proxies, for plain http.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Proxy.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy
{

// What a system's own settings say about proxies, for plain http.
struct UPDRAFT_LEGACY_EXPORT ProxySettings
{
    std::optional<Proxy> http;
    std::vector<std::string> exceptions; // "*.corp", "10.*", "169.254/16"
    bool simpleNames = false;            // names without a dot are reached directly, too

    // Windows' ProxyServer ("server:80" or "http=server:80;ftp=...") and ProxyOverride ("10.*;<local>").
    static ProxySettings fromWindows(std::string_view servers, std::string_view override);
    std::optional<Proxy> forServer(const std::string& server) const; // nullopt = straight there
    static bool loopback(const std::string& server);

private:
    bool excepted(const std::string& server) const;
    static bool matches(std::string_view pattern, std::string_view name);
    static bool inNetwork(const std::string& server, const std::string& network);
};

} // namespace updraft::legacy
