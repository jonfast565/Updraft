// +--------------------------------------------------------------------------------------------------+
// | File:        Proxy.h                                                                             |
// | Description: A web proxy.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::legacy
{

// A web proxy. It can see and hold back what is fetched, but not change it unnoticed: signature, size and SHA-256 are
// checked.
struct UPDRAFT_LEGACY_EXPORT Proxy
{
    std::string server;
    int port = 8080;
    std::string user;
    std::string password;

    // The settings' "proxy", as the agent's: http://[user:password@]server:port, or "none". nullopt with *why.
    static std::optional<Proxy> parse(std::string_view url, std::string* why);

    bool none() const { return server.empty(); } // straight there, whatever the system says

    std::string authorization() const; // of a Proxy-Authorization header; "" without a user

    std::string text() const { return server + ":" + std::to_string(port); } // never the password
};

} // namespace updraft::legacy
