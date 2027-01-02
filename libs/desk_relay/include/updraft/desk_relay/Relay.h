// +--------------------------------------------------------------------------------------------------+
// | File:        Relay.h                                                                             |
// | Description: Joins the two sides of a screen-sharing or terminal session and passes whole        |
// |              messages between them, for requests that any HttpServer hands to serve().           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/desk_relay/Export.h"
#include "updraft/desk_relay/RelayPath.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"
#include "updraft/live/Parcel.h"
#include "updraft/live/Transport.h"
#include "updraft/model/LineProof.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::desk_relay
{

// Joins the two sides of a screen-sharing or terminal session and passes whole messages between them, for requests that
// any HttpServer hands to serve(). The messages are sealed end to end, so it can delay or drop them and nothing more.
// It knows a session only once the fleet server queued its signed command (allow()), takes one client for each side,
// each with its own ticket (fleet::RelayTicket), over a WebSocket, server-sent events or long polling (live::Parcel),
// and closes both at the end of the grant or as soon as either leaves. Every function may be called from any thread.
class UPDRAFT_DESK_RELAY_EXPORT Relay
{
public:
    struct Options
    {
        // both must be set: each side's tickets are made from one of them
        std::string agentKey;
        std::string viewerKey;
        std::size_t maxSessions = 32;
        std::size_t maxMessage = 512 * 1024;
        std::size_t maxQueued = 4 * 1024 * 1024; // waiting for one side; past it the other is not read
        std::vector<live::Transport> offers{};   // empty: all
        std::chrono::seconds silence{ 40 };      // a side without a WebSocket is gone after this long without a request
    };

    explicit Relay(Options o);
    ~Relay();
    Relay(const Relay&) = delete;
    Relay& operator=(const Relay&) = delete;

    // Whether a server at this address may carry a relay: without TLS only on this machine.
    static bool mayListen(const http::HttpServer::Options& o, std::string* err);

    static bool owns(const http::Request& r) { return RelayPath::parse(r.path).has_value(); }

    void serve(const http::ResponderPtr& s, const http::Request& r);

    // For a machine that can ask only one thing at a time and comes through another door (the fleet server's port for
    // old clients, which knows who it is): one parcel that hands over its messages and asks for the next, held for at
    // most `hold`. `done` is called once, from any thread and maybe under this relay's lock, with an HTTP status and
    // the relay's parcel.
    struct Exchange
    {
        std::string session;
        std::string link;
        std::string ticket;
        live::Parcel parcel;
        std::chrono::milliseconds hold{ 400 };
        std::function<void(int status, const std::string& parcel)> done;
    };

    void exchange(Exchange e);

    // For such a machine, a WebSocket that stays open, both ways at once, with packed parcels in `proof`'s frames. They
    // have the same numbers as those of exchange(), so it can go from one to the other at any time. A wrong or a
    // missing proof ends the line; the session goes on with requests.
    struct Join
    {
        std::string session;
        std::string link;
        std::string ticket;
        LineProof proof;
    };

    void join(const http::ResponderPtr& s, const http::Request& upgrade, Join j);

    // This session may be joined until then. False when there are too many.
    bool allow(const std::string& session, base::TimePoint until);
    bool hasRoomFor(const std::string& session) const; // whether allow() would take it
    bool has(const std::string& session) const;
    void end(const std::string& session); // closes both sides within a second
    std::size_t sessions() const;

    struct Impl;

private:
    std::shared_ptr<Impl> d;
};

} // namespace updraft::desk_relay
