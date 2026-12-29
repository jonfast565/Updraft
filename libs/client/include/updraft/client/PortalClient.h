// +--------------------------------------------------------------------------------------------------+
// | File:        PortalClient.h                                                                      |
// | Description: "Get software" as the agent tells it over the portal socket                         |
// |              (agent::PortalEndpoint), which ordinary users reach even where the agent's main     |
// |              socket is an administrator's.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/client/Export.h"
#include "updraft/io/Reactor.h"
#include "updraft/io/Timer.h"
#include "updraft/ipc/AsyncClient.h"

#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::client
{

// "Get software" as the agent tells it over the portal socket (agent::PortalEndpoint), which ordinary users reach even
// where the agent's main socket is an administrator's. An agent whose portal is off has none: then this only looks
// again now and then. Everything runs on the reactor's thread.
class UPDRAFT_CLIENT_EXPORT PortalClient
{
public:
    struct Listener
    {
        std::function<void()> changed;                       // the connection or the packages
        std::function<void(const std::string& id)> progress; // of one package
        std::function<void(const std::string& id)> details;  // they came
        std::function<void(const std::string& icon, const std::string& png)>
            icon; // a picture's bytes, "" when it can't be had
        // what became of install, remove or request: `why` is one of SoftwareOffer's words, "" when it is under way
        std::function<void(const std::string& verb, const std::string& id, const std::string& why)> answered;
        std::function<void(const std::string& event)> other; // of the self-service (agent::SelfService)
    };

    struct Progress
    {
        std::string phase;
        double done = -1;
        double remaining = -1;
    };

    // The first of these agents that answers is this computer's: the machine-wide one comes first.
    PortalClient(io::Reactor& reactor, const std::vector<std::string>& agentNames);
    PortalClient(const PortalClient&) = delete;
    PortalClient& operator=(const PortalClient&) = delete;
    ~PortalClient();

    void setListener(Listener l) { m_listener = std::move(l); }

    void setEvery(std::chrono::milliseconds every) { m_every = every; }

    void start();

    bool connected() const { return m_ipc != nullptr; }

    bool loaded() const { return m_loaded; } // connected, and the whole list was read

    bool checking() const { return m_checking; } // the agent looks for updates

    bool offers() const { return m_offers; } // the portal is on, and the fleet has a catalogue

    bool expired() const { return m_expired; } // nothing can be installed until a new catalogue comes

    const std::string& problem() const { return m_problem; } // why the list could not be read

    const std::vector<base::Json>& packages() const { return m_packages; }

    const std::vector<base::Json>& categories() const { return m_categories; } // {id, name, parent}

    const std::vector<base::Json>& collections() const { return m_collections; } // {id, name, summary, packages}

    const base::Json* package(const std::string& id) const;
    std::optional<Progress> progress(const std::string& id) const;
    base::Json detailsOf(const std::string& id) const; // empty until they were asked for and came

    void refresh();
    void checkNow();
    // Any other question of this socket; `then` always hears an answer, unless this object goes first.
    void call(const std::string& method, const base::Json& params, std::function<void(const ipc::Reply&)> then);
    void loadDetails(const std::string& id);
    void wantIcon(const std::string& icon); // `Listener::icon` answers, once for each

    void install(const std::string& id) { ask("install", "portalInstall", id, {}); }

    void remove(const std::string& id) { ask("remove", "portalRemove", id, {}); }

    void request(const std::string& id, const std::string& note) { ask("request", "portalRequest", id, note); }

private:
    void tick();
    bool connect();
    void lost();
    void event(const std::string& name, const base::Json& params);
    void read(std::size_t offset);
    void part(std::size_t offset, const base::Json& part);
    void done(const std::string& problem);
    void ask(const char* verb, const char* method, const std::string& id, const std::string& note);
    void nextIcon();
    void gotIcon(const std::string& icon, const ipc::Reply& reply);
    static std::vector<base::Json> list(const base::Json& array);

    io::Reactor& m_reactor;
    std::vector<std::string> m_names;
    std::unique_ptr<ipc::AsyncClient> m_ipc;
    io::Timer m_timer;
    std::chrono::milliseconds m_every{ 15000 };
    Listener m_listener;
    bool m_loaded = false;
    bool m_offers = false;
    bool m_checking = false;
    bool m_expired = false;
    bool m_reading = false;
    bool m_again = false;
    bool m_tried = false;
    std::string m_problem;
    std::vector<base::Json> m_packages;
    std::vector<base::Json> m_categories;
    std::vector<base::Json> m_collections;
    // while they come in parts
    std::vector<base::Json> m_newPackages;
    std::vector<base::Json> m_newCategories;
    std::vector<base::Json> m_newCollections;
    std::int64_t m_newSerial = -1;
    std::int64_t m_newTotal = 0;
    bool m_newExpired = false;
    bool m_newEnabled = false;
    std::map<std::string, std::size_t> m_at; // id -> its place in m_packages
    std::map<std::string, Progress> m_progress;
    std::map<std::string, base::Json> m_details;
    std::deque<std::string> m_icons; // one at a time: they are large for this socket
    std::set<std::string> m_coming;  // the agent fetches them, and tells
    bool m_asking = false;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::client
