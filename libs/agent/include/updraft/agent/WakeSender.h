// +--------------------------------------------------------------------------------------------------+
// | File:        WakeSender.h                                                                        |
// | Description: Sends Wake-on-LAN packets for signed wake commands: UDP broadcasts on the networks  |
// |              this machine is on, nowhere else.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/fleet/Wake.h"
#include "updraft/io/Timer.h"

#include <chrono>
#include <deque>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace updraft::agent
{

// Sends Wake-on-LAN packets for signed wake commands: UDP broadcasts on the networks this machine is on, nowhere else.
// Nobody answers such a packet, so the most it can say is "sent". Scheduler thread only.
class UPDRAFT_AGENT_EXPORT WakeSender
{
public:
    static constexpr int kPort = 9;   // "discard", the usual one
    static constexpr int kRounds = 3; // a sleeping card may miss one
    static constexpr std::size_t kMaxPerMinute = 100;

    struct Destination
    {
        // the broadcast address, and this machine's address on that network
        std::string address;
        std::string from;
        int port = kPort;
    };

    using Destinations = std::function<std::vector<Destination>()>;

    explicit WakeSender(io::Scheduler& scheduler, Destinations destinations = &WakeSender::broadcasts);
    // "" once the first round went out; else busy (too many within a minute), network (not on one) or send.
    std::string send(const fleet::Wake& wake);

    // Six bytes of 0xff, then the address sixteen times.
    static std::string packet(const std::string& mac);
    static std::vector<Destination> broadcasts();

private:
    bool round(const std::vector<Destination>& to) const;
    void again();

    Destinations m_destinations;
    io::Timer m_timer;
    std::vector<std::string> m_packets;
    int m_left = 0;
    std::deque<std::pair<std::chrono::steady_clock::time_point, std::size_t>> m_recent; // when, how many addresses
};

} // namespace updraft::agent
