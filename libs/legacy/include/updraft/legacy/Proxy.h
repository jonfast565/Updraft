#pragma once
#include "updraft/legacy/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy {

// A web proxy. It can see and hold back what is fetched, but not change it unnoticed: signature, size and SHA-256 are checked.
struct UPDRAFT_LEGACY_EXPORT Proxy {
    std::string server;
    int port = 8080;
    std::string user, password;

    // The settings' "proxy", as the agent's: http://[user:password@]server:port, or "none". nullopt with *why.
    static std::optional<Proxy> parse(std::string_view url, std::string *why);
    bool none() const { return server.empty(); }   // straight there, whatever the system says
    std::string authorization() const;   // of a Proxy-Authorization header; "" without a user
    std::string text() const { return server + ":" + std::to_string(port); }   // never the password
};

// What a system's own settings say about proxies, for plain http.
struct UPDRAFT_LEGACY_EXPORT ProxySettings {
    std::optional<Proxy> http;
    std::vector<std::string> exceptions;   // "*.corp", "10.*", "169.254/16"
    bool simpleNames = false;              // names without a dot are reached directly, too

    // Windows' ProxyServer ("server:80" or "http=server:80;ftp=...") and ProxyOverride ("10.*;<local>").
    static ProxySettings fromWindows(std::string_view servers, std::string_view override);
    std::optional<Proxy> forServer(const std::string &server) const;   // nullopt = straight there
    static bool loopback(const std::string &server);

private:
    bool excepted(const std::string &server) const;
    static bool matches(std::string_view pattern, std::string_view name);
    static bool inNetwork(const std::string &server, const std::string &network);
};

} // namespace updraft::legacy
