#include "updraft/discover_net/Network.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

namespace updraft::discover
{

std::vector<Network> Network::here()
{
    constexpr ULONG kFlags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    std::vector<Network> networks;
    std::vector<unsigned char> buffer(16 * 1024);
    ULONG size = ULONG(buffer.size());

    const auto ask = [&]
    {
        return GetAdaptersAddresses(AF_INET, kFlags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()),
                                    &size);
    };

    ULONG rc = ask();

    if (rc == ERROR_BUFFER_OVERFLOW)
    {
        buffer.resize(size);
        rc = ask();
    }

    if (rc != NO_ERROR)
    {
        return networks;
    }

    for (auto* card = reinterpret_cast<const IP_ADAPTER_ADDRESSES*>(buffer.data()); card; card = card->Next)
    {
        const bool usable = card->OperStatus == IfOperStatusUp &&
                            (card->IfType == IF_TYPE_ETHERNET_CSMACD || card->IfType == IF_TYPE_IEEE80211);
        for (auto* a = usable ? card->FirstUnicastAddress : nullptr; a; a = a->Next)
        {
            const auto* in = reinterpret_cast<const sockaddr_in*>(a->Address.lpSockaddr);
            const auto bits = a->OnLinkPrefixLength;
            if (bits > 0 && bits < 31)
            {
                networks.push_back({ ntohl(in->sin_addr.s_addr), ~std::uint32_t(0) << (32 - bits) });
            }
        }
    }

    return networks;
}

} // namespace updraft::discover
