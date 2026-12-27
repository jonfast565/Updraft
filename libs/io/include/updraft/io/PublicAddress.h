// +--------------------------------------------------------------------------------------------------+
// | File:        PublicAddress.h                                                                     |
// | Description: Whether an address is one of the public internet: not this computer, a private or   |
// |              local network, a cloud's metadata service, multicast, or anything reserved.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"

#include <span>

struct sockaddr;

namespace updraft::io
{

// Whether an address is one of the public internet: not this computer, a private or local network, a cloud's metadata
// service, multicast, or anything reserved. An IPv4 address inside an IPv6 one counts as itself. For requests to
// addresses that a stranger named (HttpRequest::publicOnly).
class UPDRAFT_IO_EXPORT PublicAddress
{
public:
    static bool is(std::span<const unsigned char> bytes); // 4 or 16 in network order; anything else is not
    static bool is(const sockaddr* a);

private:
    static bool v4(std::span<const unsigned char> b);
    static bool v6(std::span<const unsigned char> b);
};

} // namespace updraft::io
