#include "NetworkWatch.h"

#include "updraft/discover_net/Network.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

NetworkWatch::NetworkWatch(io::Scheduler& scheduler, std::function<void()> changed)
    : m_changed(std::move(changed)),
      m_addresses(addresses()),
      m_last(Wall::now()),
      m_timer(scheduler)
{
    const auto callback = [this]
    {
        look();
    };

    m_timer.setCallback(callback);
    m_timer.start(kEvery);
}

std::vector<std::uint32_t> NetworkWatch::addresses()
{
    std::vector<std::uint32_t> all;

    for (const discover::Network& network : discover::Network::here())
    {
        all.push_back(network.address);
    }

    std::ranges::sort(all);
    return all;
}

void NetworkWatch::look()
{
    const auto now = Wall::now();
    auto current = addresses();
    const bool slept = now - m_last > 4 * kEvery;
    const bool moved = !current.empty() && current != m_addresses; // without any network there is nothing to try

    m_last = now;

    if (!current.empty())
    {
        m_addresses = std::move(current);
    }

    m_timer.start(kEvery);

    if (slept || moved)
    {
        m_changed();
    }
}

} // namespace updraft::agent
