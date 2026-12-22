#pragma once
#include "updraft/base/Time.h"
#include "updraft/desk_relay/Export.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::desk_relay {

// Which side of which session a request asks for: <prefix>/v1/desk/<session>/agent or .../viewer.
struct UPDRAFT_DESK_RELAY_EXPORT RelayPath {
    std::string session;
    bool agent = false;
    static std::optional<RelayPath> parse(std::string_view target);
};

// Joins the two sides of a screen-sharing session by WebSocket and passes whole messages between them. The messages
// are sealed end to end, so it can delay or drop them and nothing more. It knows a session only once the fleet server
// queued its signed command (allow()), takes one socket for each side, each with its own ticket (fleet::RelayTicket),
// and closes both at the end of the grant or as soon as either leaves.
class UPDRAFT_DESK_RELAY_EXPORT RelayServer {
public:
    struct Options {
        std::string bindAddress = "127.0.0.1";
        std::uint16_t port = 0;                    // 0 = any free port
        std::string tlsCert, tlsKey;               // PEM; without them only a loopback address is accepted
        std::string reportToken, viewerKey;        // both must be set: each side's tickets are made from one of them
        std::size_t maxSessions = 32;
        std::size_t maxConnections = 128;
        std::size_t maxMessage = 512 * 1024;
        std::size_t maxQueued = 4 * 1024 * 1024;   // waiting for one side; past it the other is not read
    };
    explicit RelayServer(Options o);
    ~RelayServer();
    RelayServer(const RelayServer &) = delete;
    RelayServer &operator=(const RelayServer &) = delete;

    bool start(std::string *err);
    std::uint16_t port() const;
    std::string scheme() const { return m_opt.tlsCert.empty() ? "ws" : "wss"; }
    // Any thread: this session may be joined until then. False when there are too many.
    bool allow(const std::string &session, base::TimePoint until);
    bool hasRoomFor(const std::string &session) const;   // whether allow() would take it
    bool has(const std::string &session) const;
    void end(const std::string &session);                // any thread: closes both sides within a second
    std::size_t sessions() const;

    struct Impl;

private:
    Options m_opt;
    std::unique_ptr<Impl> d;
};

} // namespace updraft::desk_relay
