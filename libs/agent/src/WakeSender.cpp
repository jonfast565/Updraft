#include "updraft/agent/WakeSender.h"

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

namespace
{

// One UDP socket that may broadcast, sending from one of this machine's addresses.
class Broadcaster
{
public:
    explicit Broadcaster(const std::string& from)
        : m_fd(::socket(AF_INET, SOCK_DGRAM, 0))
    {
        const int on = 1;
        sockaddr_in a = addressOf(from, 0);
        m_ok = valid() &&
               ::setsockopt(m_fd, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&on), sizeof on) == 0 &&
               ::bind(m_fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0;
    }

    ~Broadcaster()
    {
#ifdef _WIN32
        if (valid())
        {
            ::closesocket(m_fd);
        }
#else
        if (valid())
        {
            ::close(m_fd);
        }
#endif
    }

    Broadcaster(const Broadcaster&) = delete;
    Broadcaster& operator=(const Broadcaster&) = delete;

    bool send(const std::string& packet, const std::string& to, int port) const
    {
        const sockaddr_in a = addressOf(to, port);
        return m_ok && ::sendto(m_fd, packet.data(), int(packet.size()), 0, reinterpret_cast<const sockaddr*>(&a),
                                sizeof a) == long(packet.size());
    }

private:
#ifdef _WIN32
    using Socket = SOCKET;

    bool valid() const { return m_fd != INVALID_SOCKET; }
#else
    using Socket = int;

    bool valid() const { return m_fd >= 0; }
#endif
    static sockaddr_in addressOf(const std::string& dotted, int port)
    {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(std::uint16_t(port));
        inet_pton(AF_INET, dotted.c_str(), &a.sin_addr);
        return a;
    }

    Socket m_fd;
    bool m_ok = false;
};

} // namespace

WakeSender::WakeSender(io::Scheduler& scheduler, Destinations destinations)
    : m_destinations(std::move(destinations)),
      m_timer(scheduler)
{
    m_timer.setRepeating(true);
    m_timer.setCallback(
        [this]
        {
            again();
        });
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

    const std::size_t recent = std::accumulate(m_recent.begin(), m_recent.end(), std::size_t(0),
                                               [](std::size_t n, const auto& e)
                                               {
                                                   return n + e.second;
                                               });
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
        any |= std::all_of(m_packets.begin(), m_packets.end(),
                           [&](const std::string& p)
                           {
                               return socket.send(p, d.address, d.port);
                           });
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
