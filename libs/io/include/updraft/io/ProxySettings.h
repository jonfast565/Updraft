// +--------------------------------------------------------------------------------------------------+
// | File:        ProxySettings.h                                                                     |
// | Description: A platform's static proxy settings, read by io::SystemProxy (macOS: the network     |
// |              preferences; Windows: the Internet settings), and the rules Qt applies to them.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"
#include "updraft/io/Proxy.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::io
{

// A platform's static proxy settings, read by io::SystemProxy (macOS: the network preferences; Windows: the Internet
// settings), and the rules Qt applies to them. Kept free of OS calls so the rules are tested everywhere.
struct UPDRAFT_IO_EXPORT ProxySettings
{
    std::optional<Proxy> http;
    std::optional<Proxy> https;
    std::optional<Proxy> socks;
    std::vector<std::string> exceptions; // host wildcards ("*.local") and subnets ("169.254/16", "fe80::/10")
    bool excludeSimpleHosts = false;     // names without a dot (macOS option; Windows "<local>")
    std::string pacUrl;                  // a proxy auto-configuration script, used before the static proxies
    bool autoDetect = false;             // Windows: WPAD

    bool operator==(const ProxySettings&) const = default;
};

} // namespace updraft::io
