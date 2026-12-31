#include "updraft/agent/WakeSender.h"

#include "Broadcaster.h"
#include "updraft/machine_facts/NetworkCard.h"

#include <algorithm>
#include <numeric>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace updraft::agent
{

WakeSender::WakeSender(io::Scheduler& scheduler, Destinations destinations)
    : m_destinations(std::move(destinations)),
      m_timer(scheduler)
{
    m_timer.setRepeating(true);

    const auto callback = [this]
    {
        again();
    };

    m_timer.setCallback(callback);
}

std::string WakeSender::packet(const std::string& mac)
{
    std::string bytes;

    for (std::size_t i = 0; i + 1 < mac.size(); i += 3)
    {
        bytes += char(std::stoi(mac.substr(i, 2), nullptr, 16));
    }

    std::string out(6, '\xff');

    for (int i = 0; i < 16; ++i)
    {
        out += bytes;
    }

    return out;
}

std::vector<WakeSender::Destination> WakeSender::broadcasts()
{
    std::vector<Destination> out;

    for (const NetworkCard& c : NetworkCard::all())
    {
        if (!c.broadcast.empty())
        {
            out.push_back({ c.broadcast, c.address, kPort });
        }
    }

    return out;
}

std::string WakeSender::send(const fleet::Wake& wake)
{
    const auto now = std::chrono::steady_clock::now();

    while (!m_recent.empty() && now - m_recent.front().first > std::chrono::minutes(1))
    {
        m_recent.pop_front();
    }

    const auto addCount = [](std::size_t n, const auto& e)
    {
        return n + e.second;
    };

    const std::size_t recent = std::accumulate(m_recent.begin(), m_recent.end(), std::size_t(0), addCount);
    if (recent + wake.macs.size() > kMaxPerMinute)
    {
        return "busy";
    }

    const auto to = m_destinations();

    if (to.empty())
    {
        return "network";
    }

    std::vector<std::string> packets;

    for (const std::string& mac : wake.macs)
    {
        packets.push_back(packet(mac));
    }

    // a command that comes while an earlier one is still being repeated joins it
    m_packets.insert(m_packets.end(), packets.begin(), packets.end());

    if (!round(to))
    {
        m_packets.clear();
        m_timer.stop();
        return "send";
    }

    m_recent.emplace_back(now, wake.macs.size());
    m_left = kRounds - 1;
    m_timer.start(std::chrono::milliseconds(500));
    return {};
}

// Every packet on every network; true when one network at least took them all.
bool WakeSender::round(const std::vector<Destination>& to) const
{
    bool any = false;

    for (const Destination& d : to)
    {
        const Broadcaster socket(d.from);

        const auto matches = [&](const std::string& p)
        {
            return socket.send(p, d.address, d.port);
        };

        any |= std::ranges::all_of(m_packets, matches);
    }

    return any;
}

void WakeSender::again()
{
    round(m_destinations());

    if (--m_left > 0)
    {
        return;
    }

    m_timer.stop();
    m_packets.clear();
}

} // namespace updraft::agent
