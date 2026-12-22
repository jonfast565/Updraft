#pragma once
#include "updraft/sealed/Link.h"
#include "updraft/desk_net/Export.h"

#include <memory>
#include <string>

namespace updraft::ws { class Client; }

namespace updraft::desk_net {

// One side of a session on the relay (desk_relay::RelayServer), on a thread of its own. It connects directly: an HTTP
// proxy is not used.
class UPDRAFT_DESK_NET_EXPORT RelayLink final : public sealed::Link {
public:
    enum class Role { Agent, Viewer };
    struct Options {
        std::string url;       // the grant's relay: wss://host[:port][/path], or ws:// to this machine
        std::string session;
        Role role = Role::Viewer;
        std::string ticket;    // fleet::RelayTicket for this side; a secret, never logged
        std::string caFile;    // tests: trust this certificate instead of the system's
    };
    explicit RelayLink(Options o);
    ~RelayLink() override;

    // closed() says: unreachable, tls, refused (the relay turned it down), taken (someone else has this side) or disconnected.
    void open(Events events) override;
    void send(std::string message) override;
    std::size_t queued() const override;
    void close() override;

private:
    std::unique_ptr<ws::Client> m_client;
};

} // namespace updraft::desk_net
