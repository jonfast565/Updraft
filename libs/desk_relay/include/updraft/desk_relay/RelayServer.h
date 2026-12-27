#pragma once
#include "updraft/base/Time.h"
#include "updraft/desk_relay/Export.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/live/Messages.h"
#include "updraft/live/Parcel.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::desk_relay
{

// Which side of which session a request asks for: <prefix>/v1/desk/<session>/agent or .../viewer.
struct UPDRAFT_DESK_RELAY_EXPORT RelayPath
{
    std::string session;
    bool agent = false;
    static std::optional<RelayPath> parse(std::string_view target);
};

// Joins the two sides of a screen-sharing or terminal session and passes whole messages between them, for requests that
// any HttpServer hands to serve(). The messages are sealed end to end, so it can delay or drop them and nothing more. It
// knows a session only once the fleet server queued its signed command (allow()), takes one client for each side, each
// with its own ticket (fleet::RelayTicket), over a WebSocket, server-sent events or long polling (live::Parcel), and closes both at the end of the grant or as soon as either leaves.
// Every function may be called from any thread.
class UPDRAFT_DESK_RELAY_EXPORT Relay
{
public:
    struct Options
    {
        std::string agentKey, viewerKey; // both must be set: each side's tickets are made from one of them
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

    // For a machine that can ask only one thing at a time and comes through another door (the fleet server's port for old clients, which
    // knows who it is): one parcel that hands over its messages and asks for the next, held for at most `hold`. `done` is called once,
    // from any thread and maybe under this relay's lock, with an HTTP status and the relay's parcel.
    struct Exchange
    {
        std::string session, link, ticket;
        live::Parcel parcel;
        std::chrono::milliseconds hold{ 400 };
        std::function<void(int status, const std::string& parcel)> done;
    };

    void exchange(Exchange e);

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

// A relay with a port of its own.
class UPDRAFT_DESK_RELAY_EXPORT RelayServer
{
public:
    struct Options : Relay::Options
    {
        std::string bindAddress = "127.0.0.1";
        std::uint16_t port = 0;      // 0 = any free port
        std::string tlsCert, tlsKey; // PEM; without them only a loopback address is accepted
    };

    explicit RelayServer(Options o)
        : m_opt(std::move(o)),
          m_own(std::make_unique<Relay>(m_opt)),
          m_relay(*m_own)
    {}

    RelayServer(Options o, Relay& shared)
        : m_opt(std::move(o)),
          m_relay(shared)
    {} // another door to a relay that outlives this

    bool start(std::string* err);

    std::uint16_t port() const { return m_http ? m_http->port() : 0; }

    std::string scheme() const { return m_opt.tlsCert.empty() ? "ws" : "wss"; }

    bool allow(const std::string& session, base::TimePoint until) { return m_relay.allow(session, until); }

    bool has(const std::string& session) const { return m_relay.has(session); }

    void end(const std::string& session) { m_relay.end(session); }

    std::size_t sessions() const { return m_relay.sessions(); }

private:
    Options m_opt;
    std::unique_ptr<Relay> m_own;
    Relay& m_relay;
    std::unique_ptr<http::HttpServer> m_http;
};

} // namespace updraft::desk_relay
