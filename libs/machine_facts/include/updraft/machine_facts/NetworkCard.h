// +--------------------------------------------------------------------------------------------------+
// | File:        NetworkCard.h                                                                       |
// | Description: This machine's network cards as Wake-on-LAN sees them.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_facts/Export.h"

#include <cstddef>
#include <string>
#include <vector>

namespace updraft::agent
{

// This machine's network cards as Wake-on-LAN sees them.
struct UPDRAFT_MACHINE_FACTS_EXPORT NetworkCard
{
    std::string name;
    std::string mac;       // "aa:bb:cc:dd:ee:ff"
    std::string address;   // IPv4, "" when it has none now
    std::string broadcast; // that network's IPv4 broadcast address, "" when it has none

    static constexpr std::size_t kMaxCards = 8;
    // Wired and wireless cards; not loopback, tunnels, bridges or the adapters of virtual machines and containers.
    static std::vector<NetworkCard> all();

    static std::vector<NetworkCard> usable(std::vector<NetworkCard> cards);
};

} // namespace updraft::agent
