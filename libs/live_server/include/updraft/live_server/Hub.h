// +--------------------------------------------------------------------------------------------------+
// | File:        Hub.h                                                                               |
// | Description: The server's end of the live channel.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"
#include "updraft/live/Hello.h"
#include "updraft/live/Transport.h"
#include "updraft/live/Transports.h"
#include "updraft/live_server/Export.h"

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace updraft::live
{

// The server's end of the live channel. It keeps the lines open, however each came, and tells a line when what it
// watches has another version than it was told last. What the versions are is asked of the server (Hooks::now), on the
// hub's own thread and never with a lock of the hub held. A line has at most one message owed to it, whatever happens
// meanwhile.
class UPDRAFT_LIVE_SERVER_EXPORT Hub
{
public:
    struct Options
    {
        std::vector<Transport> offers = Transports::all();
        std::size_t most = room();                                 // lines; past it 503
        std::chrono::milliseconds hold = std::chrono::seconds(50); // a poll without news is answered after this
        std::chrono::milliseconds beat =
            std::chrono::seconds(25); // a sign of life for a stream, which proxies cut when idle
        std::chrono::milliseconds greeting = std::chrono::seconds(10); // a WebSocket must say hello by then
    };

    // One client: who it is (Hooks::now understands it) and how it is told.
    struct Who
    {
        std::string kind; // "agent", "console"
                          // the account and its sign-in; empty for an agent
        std::string id;
        std::string session;
        std::chrono::milliseconds apart{ 0 }; // at least this long between two messages
        std::chrono::milliseconds spread
        {
            0
        }; // told together, each is asked to wait this much longer than the one before
    };

    struct Now
    {
        Topics topics;
        std::string key; // a newer line with the same kind and key replaces this one; "" = any number
    };

    struct Hooks
    {
        std::function<std::optional<Now>(const Who&, const Hello&)> now; // nullopt: this line may not go on
    };

    Hub(Options options, Hooks hooks);
    ~Hub(); // not with a lock held that Hooks::now takes
    Hub(const Hub&) = delete;
    Hub& operator=(const Hub&) = delete;

    // A request for a line: a WebSocket, or a POST with the hello, answered by a stream of events when it accepts that.
    void serve(const http::ResponderPtr& s, const http::Request& r, Who who);
    // Something changed: the lines of that kind this is true for are looked at again. Any thread.
    void changed(const std::string& kind, const std::function<bool(const Hello&)>& whom = {});
    // What the line with that key would say now, had it said hello again.
    void update(const std::string& kind, const std::string& key, const base::Json& fields);

    std::size_t count(const std::string& kind) const;
    std::optional<Transport> transportOf(const std::string& kind, const std::string& key) const;
    static std::size_t room(); // half the connections this process may have, so that others still get in

    struct Impl;

private:
    std::shared_ptr<Impl> d;
};

} // namespace updraft::live
