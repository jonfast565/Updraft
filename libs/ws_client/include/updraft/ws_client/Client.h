// +--------------------------------------------------------------------------------------------------+
// | File:        Client.h                                                                            |
// | Description: A WebSocket to a server, on a thread of its own: whole messages both ways, sent in  |
// |              the order of the calls.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ws_client/Export.h"

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace updraft::ws
{

// A WebSocket to a server, on a thread of its own: whole messages both ways, sent in the order of the calls. TLS is
// checked against the system's own trusted certificates. It connects directly: an HTTP proxy is not used.
class UPDRAFT_WS_CLIENT_EXPORT Client
{
public:
    struct Options
    {
        std::string url;    // wss or https, ws or http: which to allow without TLS is the caller's to check
        std::string bearer; // a secret, never logged; it goes in a header, never in the address
        std::string userAgent = "Updraft";
        std::vector<std::pair<std::string, std::string>> headers;
        std::string caFile; // tests: trust this certificate instead of the system's
        bool binary = false;
        std::size_t maxMessage = 512 * 1024;
        std::chrono::seconds idle{ 20 }; // without a word for this long it is over; it pings halfway
    };

    // They come on the client's thread, one at a time.
    struct Events
    {
        std::function<void()> opened;
        std::function<void(std::string message)> received;
        // unreachable, tls, taken (HTTP 409), refused (another error status) or disconnected; once, also when it never
        // opened, and not after close()
        std::function<void(std::string reason)> closed;
    };

    explicit Client(Options o);
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    void open(Events events);
    void send(std::string message); // any thread
    std::size_t queued() const;     // bytes handed to send() and not yet to the network
    // Sends what is queued first, for at most a second. No event comes once it has returned (called from one, that one
    // ends).
    void close();
    void drop();                                           // the same at once, without a goodbye
    int status() const;                                    // the HTTP status that answered, 0 = none
    std::string answered(const std::string& header) const; // a header of that answer; from opened() on

    class Impl;

private:
    std::unique_ptr<Impl> d;
};

} // namespace updraft::ws
