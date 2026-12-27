// +--------------------------------------------------------------------------------------------------+
// | File:        Peer.h                                                                              |
// | Description: The other end of the connection, from the socket itself (never from a header, which |
// |              the client writes).                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/Export.h"

#include <optional>
#include <string>

namespace updraft::http
{

// The other end of the connection, from the socket itself (never from a header, which the client writes).
struct UPDRAFT_HTTPSERVER_EXPORT Peer
{
    std::string address;   // numeric; an IPv4 client of an IPv6 socket is shown as IPv4
    std::string network;   // what limits count by: the IPv4 address, or the /64 an IPv6 client has to itself
    bool loopback = false; // this machine
    std::string site; // the /48 around an IPv6 network, which one customer may hold whole; for IPv4 the same as network
    static Peer v4(const unsigned char (&bytes)[4]);
    static Peer v6(const unsigned char (&bytes)[16]);
    static std::optional<Peer> of(const std::string& address); // written as a proxy writes it, also with a port
};

} // namespace updraft::http
