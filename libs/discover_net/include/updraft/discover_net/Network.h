// +--------------------------------------------------------------------------------------------------+
// | File:        Network.h                                                                           |
// | Description: A local network this computer is in, by one of its IPv4 addresses.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/discover_net/Export.h"

#include <cstdint>
#include <vector>

namespace updraft::discover
{

// A local network this computer is in, by one of its IPv4 addresses. Numbers are in the usual order: 0x7f000001 is
// 127.0.0.1.
struct UPDRAFT_DISCOVER_NET_EXPORT Network
{
    std::uint32_t address = 0;
    std::uint32_t mask = 0;

    bool holds(std::uint32_t other) const { return mask != 0 && (other & mask) == (address & mask); }

    std::uint32_t everybody() const { return address | ~mask; }

    // Those that are up now, without this computer's own (127.0.0.1) and without tunnels to somewhere else.
    static std::vector<Network> here();

    static bool isLoopback(std::uint32_t address) { return address >> 24 == 127; }
};

} // namespace updraft::discover
