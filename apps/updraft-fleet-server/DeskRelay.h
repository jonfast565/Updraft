#pragma once
#include "updraft/base/Json.h"
#include "updraft/desk_relay/RelayServer.h"
#include "updraft/fleet/Command.h"
#include "updraft/httpserver/HttpServer.h"

#include <functional>
#include <map>
#include <memory>
#include <string>

// The relay for desktops and terminals: off unless --desk-port is given. It admits the session of each signed desktop or terminal
// command the server queues, and tells the console where the relay is (GET /admin/desk).
class DeskRelay {
public:
    struct Options {
        int port = -1;       // -1 = no relay, 0 = any free port
        std::string url;     // what consoles and agents connect to, when that is not this server's own address and port
    };
    // Who asked for a session: an account and its sign-in; both "" = the shared admin token.
    struct Holder {
        std::string account, session;
        friend bool operator==(const Holder &, const Holder &) = default;
    };
    // `http`: the main server's address and TLS files, which the relay shares.
    bool start(const Options &o, const updraft::http::HttpServer::Options &http, const std::string &reportToken, std::string *err);
    void stop() { m_relay.reset(); }
    bool on() const { return m_relay != nullptr; }
    std::size_t sessions() const { return m_relay ? m_relay->sessions() : 0; }   // open or waiting
    std::uint16_t port() const { return m_relay ? m_relay->port() : 0; }
    std::string scheme() const { return m_relay ? m_relay->scheme() : ""; }
    static constexpr auto kLongestWait = std::chrono::hours(24);   // how far ahead such a command may expire: it holds a place
    // "" when the command may be queued (any without a session always may), else why not. It changes nothing.
    std::string refusal(const updraft::fleet::Command &c, updraft::base::TimePoint now) const;
    // The command is queued: its session may be joined.
    void admit(const updraft::fleet::Command &c, const Holder &by);
    // The bearer token for the viewer's side, "" unless `who` asked for that session. It is made from a key of this
    // server's run, never from the shared admin token or a sign-in.
    std::string ticket(const std::string &session, const Holder &who) const;
    void recheck(const std::function<bool(const Holder &)> &stillAllowed);   // ends the sessions of those who are not
    updraft::base::Json describe() const;   // {"enabled", "scheme", "port", "url"?}

private:
    std::string m_url, m_viewerKey;
    std::map<std::string, Holder> m_holders;   // by session
    std::unique_ptr<updraft::desk_relay::RelayServer> m_relay;
};
