#include "PosixFacts.h"

#include <ifaddrs.h>
#include <map>
#include <net/if.h>
#include <netinet/in.h>

namespace updraft::agent
{

std::vector<NetworkCard> PosixFacts::cards() const
{
    ifaddrs* list = nullptr;

    if (getifaddrs(&list) != 0)
    {
        return {};
    }

    std::map<std::string, NetworkCard> cards;

    for (const ifaddrs* i = list; i; i = i->ifa_next)
    {
        const std::string name = i->ifa_name;

        if (!i->ifa_addr || (i->ifa_flags & (IFF_LOOPBACK | IFF_POINTOPOINT)) || !isCard(name))
        {
            continue;
        }

        NetworkCard& card = cards[name];
        card.name = name;

        if (const std::string mac = macOf(i->ifa_addr); !mac.empty())
        {
            card.mac = mac;
        }

        if (i->ifa_addr->sa_family != AF_INET || !card.address.empty() || !(i->ifa_flags & IFF_BROADCAST) ||
            !i->ifa_broadaddr)
        {
            continue;
        }

        card.address = addressText(&reinterpret_cast<const sockaddr_in*>(i->ifa_addr)->sin_addr);
        card.broadcast = addressText(&reinterpret_cast<const sockaddr_in*>(i->ifa_broadaddr)->sin_addr);
    }

    freeifaddrs(list);
    addHardware(&cards);

    std::vector<NetworkCard> out;

    for (auto& [name, c] : cards)
    {
        out.push_back(std::move(c));
    }

    return out;
}

} // namespace updraft::agent
