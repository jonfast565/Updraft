// +--------------------------------------------------------------------------------------------------+
// | File:        RelayLink.h                                                                         |
// | Description: One side of a session on the relay (desk_relay::Relay), on a thread of its own.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk_net/Export.h"
#include "updraft/io/Proxy.h"
#include "updraft/live/Transport.h"
#include "updraft/sealed/Link.h"

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace updraft::desk_net
{

// One side of a session on the relay (desk_relay::Relay), on a thread of its own. It tries a WebSocket, then
// server-sent events, then long polling, until one of them carries something both ways; what worked for a relay is
// tried first there for a while. A WebSocket goes to the relay directly; the other two are ordinary requests and use
// the proxy.
class UPDRAFT_DESK_NET_EXPORT RelayLink final : public sealed::Link
{
public:
    enum class Role
    {
        Agent,
        Viewer
    };

    struct Options
    {
        std::string url; // the grant's relay: wss://host[:port][/path], or ws:// to this machine
        std::string session;
        Role role = Role::Viewer;
        std::string ticket;                           // fleet::RelayTicket for this side; a secret, never logged
        std::string caFile;                           // tests: trust this certificate instead of the system's
        std::vector<live::Transport> transports = {}; // which to try, best first; empty: all
        std::optional<io::Proxy> proxy = {};          // none: the system's
        std::chrono::milliseconds greeting{ 10000 };  // how long one may take until the relay's first word
    };

    explicit RelayLink(Options o);
    ~RelayLink() override;

    // closed() says: unreachable, tls, refused (the relay turned it down), taken (someone else has this side) or
    // disconnected.
    void open(Events events) override;
    void send(std::string message) override;
    std::size_t queued() const override; // without a WebSocket: until the relay has confirmed them
    void close() override;
    std::optional<live::Transport> transport() const; // the one that worked

    class Impl;

private:
    std::unique_ptr<Impl> d;
};

} // namespace updraft::desk_net
