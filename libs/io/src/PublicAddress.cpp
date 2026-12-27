#include "updraft/io/PublicAddress.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <netinet/in.h>
#include <sys/socket.h>
#endif

#include <algorithm>
#include <vector>

namespace updraft::io
{

namespace
{

struct Range
{
    std::vector<unsigned char> start;
    int bits;

    bool holds(std::span<const unsigned char> a) const
    {
        for (int i = 0; i < bits; ++i)
        {
            const auto at = std::size_t(i / 8);
            const unsigned char want = at < start.size() ? start[at] : 0;
            if (((want ^ a[at]) >> (7 - i % 8)) & 1)
            {
                return false;
            }
        }

        return true;
    }
};

bool any(const std::vector<Range>& ranges, std::span<const unsigned char> a)
{
    return std::any_of(ranges.begin(), ranges.end(),
                       [a](const Range& r)
                       {
                           return r.holds(a);
                       });
}

} // namespace

// IANA's special-purpose registry, and multicast.
bool PublicAddress::v4(std::span<const unsigned char> b)
{
    static const std::vector<Range> closed =
    {
        {
            { 0 },
            8
        },
        {
            { 10 },
            8
        },
        {
            { 100, 64 },
            10
        },
        {
            { 127 },
            8
        },
        {
            { 169, 254 },
            16
        },
        {
            { 172, 16 },
            12
        },
        {
            { 192, 0, 0 },
            24
        },
        {
            { 192, 0, 2 },
            24
        },
        {
            { 192, 88, 99 },
            24
        },
        {
            { 192, 168 },
            16
        },
        {
            { 198, 18 },
            15
        },
        {
            { 198, 51, 100 },
            24
        },
        {
            { 203, 0, 113 },
            24
        },
        {
            { 224 },
            4
        },
        {
            { 240 },
            4
        }
    };

    return !any(closed, b);
}

// Only what is handed out as global unicast (2000::/3), without the special ranges in it. Behind a NAT64 gateway the IPv4 address decides.
bool PublicAddress::v6(std::span<const unsigned char> b)
{
    static const Range mapped{ { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff }, 96 },
        nat64{ { 0x00, 0x64, 0xff, 0x9b }, 96 }, global{ { 0x20 }, 3 };

    static const std::vector<Range> closed =
    {
        {
            { 0x20, 0x01, 0x00 },
            23
        },
        {
            { 0x20, 0x01, 0x0d, 0xb8 },
            32
        },
        {
            { 0x20, 0x02 },
            16
        },
        {
            { 0x3f, 0xff },
            20
        }
    };

    if (mapped.holds(b) || nat64.holds(b))
    {
        return v4(b.subspan(12));
    }

    return global.holds(b) && !any(closed, b);
}

bool PublicAddress::is(std::span<const unsigned char> bytes)
{
    return bytes.size() == 4 ? v4(bytes) : bytes.size() == 16 && v6(bytes);
}

bool PublicAddress::is(const sockaddr* a)
{
    if (a->sa_family == AF_INET)
    {
        return is({ reinterpret_cast<const unsigned char*>(&reinterpret_cast<const sockaddr_in*>(a)->sin_addr), 4 });
    }

    return a->sa_family == AF_INET6 &&
           is({ reinterpret_cast<const unsigned char*>(&reinterpret_cast<const sockaddr_in6*>(a)->sin6_addr), 16 });
}

} // namespace updraft::io
