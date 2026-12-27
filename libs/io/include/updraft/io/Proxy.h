// +--------------------------------------------------------------------------------------------------+
// | File:        Proxy.h                                                                             |
// | Description: A proxy every request of a client goes through.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"

#include <string>

namespace updraft::io
{

// A proxy every request of a client goes through. SOCKS5 resolves host names on the proxy, as Qt's client does;
// credentials, when given, are sent to the proxy only.
struct Proxy
{
    bool socks5 = false; // else an HTTP proxy (CONNECT for https)
    std::string host;
    int port = 0;
    std::string user;
    std::string password;
    bool operator==(const Proxy&) const = default;
};

} // namespace updraft::io
