// +--------------------------------------------------------------------------------------------------+
// | File:        RelayServer.h                                                                       |
// | Description: A relay with a port of its own.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/desk_relay/Export.h"
#include "updraft/desk_relay/Relay.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/live/Parcel.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace updraft::desk_relay
{

// A relay with a port of its own.
class UPDRAFT_DESK_RELAY_EXPORT RelayServer
{
public:
    struct Options : Relay::Options
    {
        std::string bindAddress = "127.0.0.1";
        std::uint16_t port = 0; // 0 = any free port
                                // PEM; without them only a loopback address is accepted
        std::string tlsCert;
        std::string tlsKey;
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
