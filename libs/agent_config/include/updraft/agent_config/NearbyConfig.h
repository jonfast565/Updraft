// +--------------------------------------------------------------------------------------------------+
// | File:        NearbyConfig.h                                                                      |
// | Description: Downloads shared between the machines of one site (docs/nearby.md): "nearby":       |
// |              {"serve": {"enabled": true, "bind": "10.0.0.5", "port": 8071}, "from":              |
// |              ["http://10.0.0.5:8071"]}.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"
#include "updraft/base/Json.h"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace updraft::agent
{

// Downloads shared between the machines of one site (docs/nearby.md): "nearby": {"serve": {"enabled": true, "bind":
// "10.0.0.5", "port": 8071}, "from": ["http://10.0.0.5:8071"]}. Both halves are the owner's and off by default.
struct UPDRAFT_AGENT_CONFIG_EXPORT NearbyConfig
{
    static constexpr int kDefaultPort = 8071;
    static constexpr std::size_t kMaxPeers = 8;

    bool serve = false; // give this machine's cached packages to others
    std::string bind;   // one address of this machine, never "all of them"
    std::uint16_t port = kDefaultPort;
    std::vector<std::string> from; // the machines to ask before the update source: scheme://host:port, no trailing '/'

    // False with *why on anything unknown or out of range.
    static bool read(const base::Json& o, NearbyConfig* out, std::string* why);

private:
    static bool readServe(const base::Json& o, NearbyConfig* out, std::string* why);
    static bool readPeer(const base::Json& v, NearbyConfig* out, std::string* why);

    static bool onlyKeys(const base::Json& o, std::initializer_list<std::string_view> keys, const std::string& where,
                         std::string* why);
};

} // namespace updraft::agent
