// +--------------------------------------------------------------------------------------------------+
// | File:        Request.h                                                                           |
// | Description: An HTTP request as the server's handler gets it, telling a proxy in front apart     |
// |              from who really asks.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/Export.h"
#include "updraft/httpserver/Peer.h"
#include "updraft/httpserver/Query.h"

#include <map>
#include <string>

namespace updraft::http
{

struct UPDRAFT_HTTPSERVER_EXPORT Request
{
    std::string method;
    std::string path; // percent-decoded, without the query
    Query query;
    std::map<std::string, std::string> headers; // lower-case names
    std::string body;
    Peer peer;               // who is connected: a proxy, when one stands in front
    Peer client;             // who asks, for limits and records: the peer, or whom a trusted proxy names
    bool openBefore = false; // a trusted proxy says that it got this without https

    bool staysOpen = false; // the client asks for the connection to be kept for its next request

    std::string header(const std::string& name) const; // "" when absent
};

} // namespace updraft::http
