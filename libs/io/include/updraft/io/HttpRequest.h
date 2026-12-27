// +--------------------------------------------------------------------------------------------------+
// | File:        HttpRequest.h                                                                       |
// | Description: What to send over HTTP: method, address, headers, body, and how strict to be about  |
// |              proxies and public addresses.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"
#include "updraft/io/HttpHeader.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::io
{

struct UPDRAFT_IO_EXPORT HttpRequest
{
    std::string method = "GET";
    std::string url;                 // http, https or file (tests, local mirrors)
    std::vector<HttpHeader> headers; // sent as given; a header with an empty value is not sent
    std::string body;
    int timeoutMs = 0;               // inactivity timeout; 0 = the backend's default
    std::size_t readBufferBytes = 0; // pull mode: how much the backend buffers before it stops reading; 0 = no cap
    bool direct = false;             // never through a proxy, whatever the client is set to (the curl backend)
    bool publicOnly =
        // for an address a stranger named: https only, straight to a PublicAddress or not at all (the curl backend)
        false;
    bool newConnection =
        false; // not over one that is open already: what let that one through may be gone (the curl backend)
    bool allowHttp2 = true; // off for paced downloads (one connection, one stream)

    std::string header(std::string_view name) const;     // case-insensitive; "" if absent
    void setHeader(std::string name, std::string value); // replaces any header of that name
};

} // namespace updraft::io
