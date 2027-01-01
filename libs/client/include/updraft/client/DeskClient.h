// +--------------------------------------------------------------------------------------------------+
// | File:        DeskClient.h                                                                        |
// | Description: The tray app's side of the agent's desktop socket (agent::DeskBroker).              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/client/Export.h"
#include "updraft/io/Reactor.h"
#include "updraft/io/Timer.h"
#include "updraft/ipc/AsyncClient.h"
#include "updraft/ipc/ServerCheck.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::client
{

// The tray app's side of the agent's desktop socket (agent::DeskBroker). It says every few seconds what this desktop
// can do now, and hears what the agent offers. An agent whose owner has not turned screen sharing on has no such
// socket: then this only looks again now and then. Everything runs on the reactor's thread.
class UPDRAFT_CLIENT_EXPORT DeskClient
{
public:
    struct Listener
    {
        std::function<base::Json()> status;                 // {"state", "view", "control"}, asked for before each hello
        std::function<void(const base::Json& offer)> offer; // after each hello; null when nothing is offered or running
        std::function<void(const std::string& text)> notice; // something to tell the person
        std::function<void(const base::Json& sharing)>
            sharing;               // after each hello; null unless a helper shows this screen: who, control, live, code
        std::function<void()> end; // the helper's: somebody at the machine wants it over
        std::function<void(const std::string& error)> refused; // the agent did not take the hello
        std::function<void()> lost;                            // the agent went away
    };

    using Done = std::function<void(const base::Json& result, const std::string& error)>;

    DeskClient(io::Reactor& reactor, const std::string& agentName);
    ~DeskClient();
    DeskClient(const DeskClient&) = delete;
    DeskClient& operator=(const DeskClient&) = delete;

    void setListener(Listener l) { m_listener = std::move(l); }

    void setEvery(std::chrono::milliseconds every) { m_every = every; }

    void start();

    bool connected() const { return m_ipc != nullptr; }

    bool servedBySystem() const
    {
        return m_ipc && m_isSystem(m_name, m_ipc->server());
    } // from the operating system, not the agent's words

    void setServerLookup(std::function<ipc::Peer(std::intptr_t)> f) { m_serverOf = std::move(f); } // tests

    void setSystemCheck(std::function<bool(const std::string&, const ipc::Peer&)> f)
    {
        m_isSystem = std::move(f);
    } // tests

    void setPass(std::string pass) { m_pass = std::move(pass); } // a helper's: goes with every word

    void endShared() { call("deskEnd", base::Json(base::Json::Object{}), {}); }

    void answer(const std::string& id, bool allow, const std::string& why, Done done);
    void allowSeeing(const std::string& id, Done done); // and not controlling
    void sign(const std::string& id, const std::string& hostKey, const std::string& code, Done done);
    void started(const std::string& id);

    // What the viewer does now besides seeing.
    struct Doing
    {
        bool controls = false;
        bool hears = false;   // what the machine plays
        bool listens = false; // to its microphone
        bool speaks = false;
    };

    void now(const std::string& id, const Doing& doing); // at each change

    void pressAttention() { call("deskAttention", base::Json(base::Json::Object{}), {}); } // a helper's: Ctrl+Alt+Del

    void ended(const std::string& id, base::Json summary,
               Done done = {}); // reason, seconds, keys, clicks, characters, steps, of

private:
    void tick();
    void hello();
    void call(const std::string& method, base::Json params, Done done);

    io::Reactor& m_reactor;
    std::string m_name;
    std::string m_pass;
    std::function<bool(const std::string&, const ipc::Peer&)> m_isSystem = &ipc::ServerCheck::isSystemAgent;
    std::unique_ptr<ipc::AsyncClient> m_ipc;
    io::Timer m_timer;
    std::chrono::milliseconds m_every{ 4000 };
    Listener m_listener;
    std::function<ipc::Peer(std::intptr_t)> m_serverOf;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::client
