// +--------------------------------------------------------------------------------------------------+
// | File:        TrustedProxies.h                                                                    |
// | Description: The proxies in front of the server whose word about the client counts: addresses    |
// |              and networks ("10.0.0.5", "10.1.0.0/16", "fd00::/8").                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/Export.h"
#include "updraft/httpserver/Peer.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::http
{

// The proxies in front of the server whose word about the client counts: addresses and networks ("10.0.0.5",
// "10.1.0.0/16", "fd00::/8").
class UPDRAFT_HTTPSERVER_EXPORT TrustedProxies
{
public:
    static std::optional<TrustedProxies> parse(const std::vector<std::string>& names, std::string* why);
    bool contains(const Peer& p) const;
    // Who is behind them: from the end of X-Forwarded-For back, the first address that is not one of these proxies.
    // What stands before it the client may have written itself. The peer when that is no trusted proxy, or when the
    // header can't be read.
    Peer client(const Peer& peer, const std::string& forwardedFor) const;

private:
    struct Range
    {
        std::vector<unsigned char> bytes;
        int bits = 0;
    };

    static std::vector<unsigned char> bytesOf(const Peer& p);

    std::vector<Range> m_ranges;
};

} // namespace updraft::http
