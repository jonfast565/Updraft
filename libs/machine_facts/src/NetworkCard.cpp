// NetworkCard::all(): the network cards of this machine, asked of each operating system in its own way.
#include "updraft/machine_facts/NetworkCard.h"

#include "updraft/fleet/Wake.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <type_traits>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <netioapi.h>
#else
#include <arpa/inet.h>
#include <filesystem>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOBSD.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/network/IOEthernetController.h>
#include <IOKit/network/IOEthernetInterface.h>
#endif
#if !(defined(__APPLE__)) && (defined(__HAIKU__))
#include <net/if_dl.h>
#endif
#if !(defined(__APPLE__)) && !(defined(__HAIKU__))
#include <netpacket/packet.h>
#endif
#endif

namespace updraft::agent
{

namespace
{

std::string macText(const unsigned char* b)
{
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;

    for (int i = 0; i < 6; ++i)
    {
        if (i)
        {
            out += ':';
        }

        out += kHex[b[i] >> 4];
        out += kHex[b[i] & 15];
    }

    return out;
}

std::string dotted(const in_addr& a)
{
    char text[INET_ADDRSTRLEN] = {};

    return inet_ntop(AF_INET, &a, text, sizeof text) ? text : std::string();
}

}

std::vector<NetworkCard> NetworkCard::usable(std::vector<NetworkCard> cards)
{
    const auto matches = [](const NetworkCard& c)
    {
        return !fleet::Wake::validMac(c.mac);
    };

    std::erase_if(cards, matches);

    std::set<std::string> seen; // a bridge or a team of cards can share one

    const auto has = [&](const NetworkCard& c)
    {
        return !seen.insert(c.mac).second;
    };

    std::erase_if(cards, has);

    // when there are too many to report, the ones in use now, and then the first built in (en0 before en9), are kept
    const auto isBefore = [](const NetworkCard& a, const NetworkCard& b)
    {
        return std::tuple(a.address.empty(), a.name.size(), a.name) <
               std::tuple(b.address.empty(), b.name.size(), b.name);
    };

    std::ranges::stable_sort(cards, isBefore);

    if (cards.size() > NetworkCard::kMaxCards)
    {
        cards.resize(NetworkCard::kMaxCards);
    }

    return cards;
}

#ifdef _WIN32
std::vector<NetworkCard> NetworkCard::all()
{
    ULONG size = 32 * 1024;
    std::vector<unsigned char> buffer(size);
    const ULONG flags =
        GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_FRIENDLY_NAME;
    ULONG rc =
        GetAdaptersAddresses(AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);

    if (rc == ERROR_BUFFER_OVERFLOW)
    {
        buffer.resize(size);
        rc = GetAdaptersAddresses(AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()),
                                  &size);
    }

    if (rc != NO_ERROR)
    {
        return {};
    }

    std::vector<NetworkCard> out;

    for (auto* adapter = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); adapter; adapter = adapter->Next)
    {
        MIB_IF_ROW2 row{};
        row.InterfaceLuid = adapter->Luid;

        const bool hardware = GetIfEntry2(&row) == NO_ERROR && row.InterfaceAndOperStatusFlags.HardwareInterface;
        if (!hardware || adapter->PhysicalAddressLength != 6 ||
            (adapter->IfType != IF_TYPE_ETHERNET_CSMACD && adapter->IfType != IF_TYPE_IEEE80211))
        {
            continue;
        }

        NetworkCard& card = out.emplace_back();
        card.name = adapter->AdapterName;
        card.mac = macText(adapter->PhysicalAddress);
        const auto* unicast = adapter->FirstUnicastAddress;

        if (!unicast || adapter->OperStatus != IfOperStatusUp)
        {
            continue;
        }

        in_addr address = reinterpret_cast<const sockaddr_in*>(unicast->Address.lpSockaddr)->sin_addr;

        card.address = dotted(address);

        const unsigned bits = std::min<unsigned>(unicast->OnLinkPrefixLength, 32);
        if (bits < 31)
        {
            // a /31 or /32 has no broadcast address
            address.s_addr |= htonl(bits == 0 ? 0xffffffffu : (1u << (32 - bits)) - 1);
            card.broadcast = dotted(address);
        }
    }

    return usable(std::move(out));
}

#endif

namespace
{

#ifndef _WIN32
// A card, by the system's own naming: macOS calls wired and wireless ones en0, en1...; Linux links a real device, and
// Haiku's name is one.
bool isCard(const std::string& name)
{
#ifdef __APPLE__
    const auto matches = [](char c)
    {
        return c >= '0' && c <= '9';
    };

    return name.starts_with("en") && name.size() > 2 && std::all_of(name.begin() + 2, name.end(), matches);
#elif defined(__HAIKU__)
    return name.starts_with("/dev/net/");
#else
    std::error_code ec;

    return std::filesystem::exists("/sys/class/net/" + name + "/device", ec);
#endif
}

#ifdef __APPLE__
template <class T> using Ref = std::unique_ptr<std::remove_pointer_t<T>, decltype([](const void *r) { CFRelease(r); })>;

// name -> hardware address, from the device tree: getifaddrs() gives programs a placeholder instead of the address.
std::map<std::string, std::string> hardwareAddresses()
{
    std::map<std::string, std::string> out;
    io_iterator_t it = 0;

    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching(kIOEthernetInterfaceClass), &it) !=
        KERN_SUCCESS)
    {
        return out;
    }

    for (io_object_t card; (card = IOIteratorNext(it)); IOObjectRelease(card))
    {
        const Ref<CFTypeRef> name(IORegistryEntryCreateCFProperty(card, CFSTR(kIOBSDNameKey), nullptr, 0));
        const Ref<CFTypeRef> mac(
            IORegistryEntrySearchCFProperty(card, kIOServicePlane, CFSTR(kIOMACAddress), nullptr,
                                            kIORegistryIterateRecursively | kIORegistryIterateParents));
        char text[64] = {};

        if (!name || !mac || CFGetTypeID(name.get()) != CFStringGetTypeID() ||
            CFGetTypeID(mac.get()) != CFDataGetTypeID())
        {
            continue;
        }

        const auto data = static_cast<CFDataRef>(mac.get());
        if (CFStringGetCString(static_cast<CFStringRef>(name.get()), text, sizeof text, kCFStringEncodingUTF8) &&
            CFDataGetLength(data) == 6)
        {
            out[text] = macText(CFDataGetBytePtr(data));
        }
    }

    IOObjectRelease(it);
    return out;
}

#endif
#if !(defined(__APPLE__)) && (defined(__HAIKU__))
std::string macOf(const sockaddr* a)
{
    const auto* link = reinterpret_cast<const sockaddr_dl*>(a);

    return a->sa_family == AF_LINK && link->sdl_alen == 6 ? macText(LLADDR(link)) : std::string();
}

#endif
#if !(defined(__APPLE__)) && !(defined(__HAIKU__))
std::string macOf(const sockaddr* a)
{
    const auto* ll = reinterpret_cast<const sockaddr_ll*>(a);

    return a->sa_family == AF_PACKET && ll->sll_halen == 6 ? macText(ll->sll_addr) : std::string();
}

#endif
#endif

}

#ifndef _WIN32
std::vector<NetworkCard> NetworkCard::all()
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

#ifndef __APPLE__
        if (const std::string mac = macOf(i->ifa_addr); !mac.empty())
        {
            card.mac = mac;
        }
#endif

        if (i->ifa_addr->sa_family != AF_INET || !card.address.empty() || !(i->ifa_flags & IFF_BROADCAST) ||
            !i->ifa_broadaddr)
        {
            continue;
        }

        card.address = dotted(reinterpret_cast<const sockaddr_in*>(i->ifa_addr)->sin_addr);
        card.broadcast = dotted(reinterpret_cast<const sockaddr_in*>(i->ifa_broadaddr)->sin_addr);
    }

    freeifaddrs(list);

#ifdef __APPLE__
    for (const auto& [name, mac] : hardwareAddresses())
    {
        if (const auto found = cards.find(name); found != cards.end())
        {
            found->second.mac = mac;
        }
    }
#endif

    std::vector<NetworkCard> out;

    for (auto& [name, c] : cards)
    {
        out.push_back(std::move(c));
    }

    return usable(std::move(out));
}

#endif

} // namespace updraft::agent
