// +--------------------------------------------------------------------------------------------------+
// | File:        DeskRelay.h                                                                         |
// | Description: The relay for desktops and terminals: off unless --desk (on this server's own port) |
// |              or --desk-port is given.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/desk_relay/Relay.h"
#include "updraft/desk_relay/RelayServer.h"
#include "updraft/fleet/Command.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

// The relay for desktops and terminals: off unless --desk (on this server's own port) or --desk-port is given. It
// admits the session of each signed desktop or terminal command the server queues, and tells the console where the
// relay is (GET /admin/desk).
class DeskRelay
{
public:
    struct Options
    {
        bool on = false; // on this server's own port
        int port = -1;   // also, or only, on a port of its own; -1 = none, 0 = any free port
        std::vector<updraft::live::Transport> offers{}; // the ways to join; empty: all
        std::string url; // what consoles and agents connect to, when that is not this server's own address and port
    };

    // Who asked for a session: an account and its sign-in. Nobody's ("") gets no ticket.
    struct Holder
    {
        std::string account;
        std::string session;
        friend bool operator==(const Holder&, const Holder&) = default;
    };

    // `http`: the main server's address and TLS files, which the relay shares.
    bool start(const Options& o, const updraft::http::HttpServer::Options& http, std::string* err);

    void stop()
    {
        m_door.reset();
        m_relay.reset();
    }

    // A request to the server's own port that is for the relay; false when it is not, or the relay is not there.
    bool serve(const updraft::http::ResponderPtr& s, const updraft::http::Request& r);
    // The line an old client keeps open for a session's machine side.
    void join(const updraft::http::ResponderPtr& s, const updraft::http::Request& upgrade,
              updraft::desk_relay::Relay::Join j);
    // One request of an old client (OldClients.h) for a session's machine side; `done` as in Relay::exchange.
    void exchange(const std::string& session, const updraft::base::Json& body,
                  std::function<void(int, updraft::base::Json)> done);

    bool on() const { return m_relay != nullptr; }

    std::size_t sessions() const { return m_relay ? m_relay->sessions() : 0; } // open or waiting

    std::uint16_t ownPort() const { return m_door ? m_door->port() : 0; } // 0 = the server's

    std::string scheme() const { return m_relay ? m_tls ? "wss" : "ws" : ""; }

    static constexpr auto kLongestWait =
        std::chrono::hours(24); // how far ahead such a command may expire: it holds a place
    // "" when the command may be queued (any without a session always may), else why not. It changes nothing.
    std::string refusal(const updraft::fleet::Command& c, updraft::base::TimePoint now) const;
    // The command is queued: its session may be joined.
    void admit(const updraft::fleet::Command& c, const Holder& by);
    // The bearer token for the viewer's side, "" unless `who` asked for that session. It is made from a key of this
    // server's run, never from a sign-in.
    std::string ticket(const std::string& session, const Holder& who) const;
    // The machine's side: handed to it with the signed command that names it, "" when that session is not waiting.
    std::string machineTicket(const std::string& session) const;
    void recheck(const std::function<bool(const Holder&)>& stillAllowed); // ends the sessions of those who are not
    updraft::base::Json describe(std::uint16_t serverPort) const;         // {"enabled", "scheme", "port", "url"?}

private:
    std::string m_url;
    std::string m_viewerKey;
    std::string m_agentKey;
    std::map<std::string, Holder> m_holders; // by session
    bool m_shared = false;
    bool m_tls = false;
    std::unique_ptr<updraft::desk_relay::Relay> m_relay;
    std::unique_ptr<updraft::desk_relay::RelayServer> m_door; // the port of its own
};
