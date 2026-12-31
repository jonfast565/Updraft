#include "Address.h"

#include <algorithm>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif
#include <string>

namespace updraft::agent
{

bool Address::single(const std::string& s)
{
    in_addr four{};
    if (inet_pton(AF_INET, s.c_str(), &four) == 1)
    {
        return four.s_addr != 0;
    }

    in6_addr six{};

    if (inet_pton(AF_INET6, s.c_str(), &six) != 1)
    {
        return false;
    }

    const auto* b = reinterpret_cast<const unsigned char*>(&six);

    const auto matches = [](unsigned char c)
    {
        return c == 0;
    };

    const bool any = std::all_of(b, b + 16, matches);

    const auto cmp = [](unsigned char c)
    {
        return c == 0;
    };

    const auto isZero = [](unsigned char c)
    {
        return c == 0;
    };

    const bool mappedAny =
        std::all_of(b, b + 10, cmp) && b[10] == 0xff && b[11] == 0xff && std::all_of(b + 12, b + 16, isZero);

    return !any && !mappedAny;
}

} // namespace updraft::agent
