#include "updraft/discover_net/Network.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>

namespace updraft::discover
{

std::vector<Network> Network::here()
{
    ifaddrs* list = nullptr;
    std::vector<Network> networks;

    if (getifaddrs(&list) != 0)
    {
        return networks;
    }

    for (const ifaddrs* i = list; i; i = i->ifa_next)
    {
        const bool usable = i->ifa_addr && i->ifa_netmask && i->ifa_addr->sa_family == AF_INET &&
                            (i->ifa_flags & IFF_UP) && (i->ifa_flags & IFF_BROADCAST) &&
                            !(i->ifa_flags & (IFF_LOOPBACK | IFF_POINTOPOINT));
        if (usable)
        {
            networks.push_back(
            {
                ntohl(reinterpret_cast<const sockaddr_in*>(i->ifa_addr)->sin_addr.s_addr),
                ntohl(reinterpret_cast<const sockaddr_in*>(i->ifa_netmask)->sin_addr.s_addr)
            });
        }
    }

    freeifaddrs(list);
    return networks;
}

} // namespace updraft::discover
