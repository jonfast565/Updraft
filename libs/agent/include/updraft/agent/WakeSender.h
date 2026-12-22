#pragma once
#include "updraft/agent/Export.h"
#include "updraft/fleet/Wake.h"
#include "updraft/io/Timer.h"

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace updraft::agent {

// This machine's network cards as Wake-on-LAN sees them.
struct UPDRAFT_AGENT_EXPORT NetworkCard {
    std::string name;
    std::string mac;          // "aa:bb:cc:dd:ee:ff"
    std::string address;      // IPv4, "" when it has none now
    std::string broadcast;    // that network's IPv4 broadcast address, "" when it has none

    static constexpr std::size_t kMaxCards = 8;
    // Wired and wireless cards; not loopback, tunnels, bridges or the adapters of virtual machines and containers.
    static std::vector<NetworkCard> all();
};

// Sends Wake-on-LAN packets for signed wake commands: UDP broadcasts on the networks this machine is on, nowhere else.
// Nobody answers such a packet, so the most it can say is "sent". Scheduler thread only.
class UPDRAFT_AGENT_EXPORT WakeSender {
public:
    static constexpr int kPort = 9;                 // "discard", the usual one
    static constexpr int kRounds = 3;               // a sleeping card may miss one
    static constexpr std::size_t kMaxPerMinute = 100;
    struct Destination {
        std::string address, from;                  // the broadcast address, and this machine's address on that network
        int port = kPort;
    };
    using Destinations = std::function<std::vector<Destination>()>;

    explicit WakeSender(io::Scheduler &scheduler, Destinations destinations = &WakeSender::broadcasts);
    // "" once the first round went out; else busy (too many within a minute), network (not on one) or send.
    std::string send(const fleet::Wake &wake);

    // Six bytes of 0xff, then the address sixteen times.
    static std::string packet(const std::string &mac);
    static std::vector<Destination> broadcasts();

private:
    bool round(const std::vector<Destination> &to) const;
    void again();

    Destinations m_destinations;
    io::Timer m_timer;
    std::vector<std::string> m_packets;
    int m_left = 0;
    std::deque<std::pair<std::chrono::steady_clock::time_point, std::size_t>> m_recent;   // when, how many addresses
};

} // namespace updraft::agent
