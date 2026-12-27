// +--------------------------------------------------------------------------------------------------+
// | File:        ProxyChoice.h                                                                       |
// | Description: Which way one request goes: straight to the host, through a proxy, or as the HTTP   |
// |              client decides by itself (curl: the http_proxy / https_proxy / all_proxy / no_proxy |
// |              environment variables).                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"
#include "updraft/io/Proxy.h"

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

} // namespace updraft::io
