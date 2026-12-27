#include "updraft/boot_net/Ipv4.h"

#include <charconv>

#ifndef _WIN32
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#endif

namespace updraft::boot_net
{

std::optional<std::uint32_t> Ipv4::parse(std::string_view dotted)
{
    std::uint32_t out = 0;

    for (int part = 0; part < 4; ++part)
    {
        const std::size_t end = part < 3 ? dotted.find('.') : dotted.size();

        if (end == std::string_view::npos || end == 0 || end > 3)
        {
            return std::nullopt;
        }

        const std::string_view digits = dotted.substr(0, end);
        unsigned value = 0;

        const auto result = std::from_chars(digits.data(), digits.data() + digits.size(), value);
        if (result.ptr != digits.data() + digits.size() || value > 255 || (digits.size() > 1 && digits[0] == '0'))
        {
            return std::nullopt;
        }

        out = (out << 8) | value;
        dotted.remove_prefix(part < 3 ? end + 1 : end);
    }

    return out;
}

std::string Ipv4::text(std::uint32_t a)
{
    return std::to_string(a >> 24) + '.' + std::to_string((a >> 16) & 255) + '.' + std::to_string((a >> 8) & 255) +
           '.' + std::to_string(a & 255);
}

bool Ipv4::isNetmask(std::uint32_t mask)
{
    return (~mask & (~mask + 1)) == 0;
}

bool Ipv4::onInterface(const std::string& interfaceName, const std::string& address)
{
#ifdef _WIN32
    (void)interfaceName;
    (void)address;
    return false;
#else
    const auto want = parse(address);
    ifaddrs* list = nullptr;

    if (!want || getifaddrs(&list) != 0)
    {
        return false;
    }

    bool found = false;

    for (const ifaddrs* i = list; i && !found; i = i->ifa_next)
    {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || interfaceName != i->ifa_name)
        {
            continue;
        }

        found = ntohl(reinterpret_cast<const sockaddr_in*>(i->ifa_addr)->sin_addr.s_addr) == *want;
    }

    freeifaddrs(list);
    return found;
#endif
}

} // namespace updraft::boot_net
