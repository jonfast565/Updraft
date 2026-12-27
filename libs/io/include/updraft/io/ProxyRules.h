#pragma once
#include "updraft/io/Export.h"
#include "updraft/io/Http.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::io
{

// Which way one request goes: straight to the host, through a proxy, or as the HTTP client decides by itself (curl:
// the http_proxy / https_proxy / all_proxy / no_proxy environment variables).
struct UPDRAFT_IO_EXPORT ProxyChoice
{
    enum class Kind
    {
        Direct,
        Via,
        Environment
    } kind = Kind::Environment;
    Proxy proxy; // for Via

    static ProxyChoice direct() { return { Kind::Direct, {} }; }

    static ProxyChoice via(Proxy p) { return { Kind::Via, std::move(p) }; }

    static ProxyChoice environment() { return {}; }

    bool operator==(const ProxyChoice&) const = default;
};

// A platform's static proxy settings, read by io::SystemProxy (macOS: the network preferences; Windows: the Internet
// settings), and the rules Qt applies to them. Kept free of OS calls so the rules are tested everywhere.
struct UPDRAFT_IO_EXPORT ProxySettings
{
    std::optional<Proxy> http, https, socks;
    std::vector<std::string> exceptions; // host wildcards ("*.local") and subnets ("169.254/16", "fe80::/10")
    bool excludeSimpleHosts = false;     // names without a dot (macOS option; Windows "<local>")
    std::string pacUrl;                  // a proxy auto-configuration script, used before the static proxies
    bool autoDetect = false;             // Windows: WPAD

    bool operator==(const ProxySettings&) const = default;
};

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
};

} // namespace updraft::io
