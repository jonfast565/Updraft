// +--------------------------------------------------------------------------------------------------+
// | File:        FleetClient.h                                                                       |
// | Description: A client of updraftfleetd's admin API.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet_client/ApiCalls.h"
#include "updraft/fleet_client/Export.h"
#include "updraft/fleet_client/Session.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"
#include "updraft/live/Line.h"

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace updraft::fleet_client
{

// A client of updraftfleetd's admin API. It keeps the latest of the four lists the console shows: a live::Line to
// the server says when one changed, and it asks for that one again. While there is no line (an older server, a network
// that lets none through) it asks for all of them every so often. It says whether the server could be reached. Writes
// (rules, commands) go through request(). Every callback runs on the scheduler's thread.
class UPDRAFT_FLEET_CLIENT_EXPORT FleetClient
{
public:
    using Callback = std::function<void(int status, const base::Json& body)>; // status 0: no answer

    struct Listener
    {
        std::function<void()> machinesChanged;
        std::function<void()> complianceChanged;
        std::function<void()> fleetChanged;
        std::function<void()> commandsChanged;
        std::function<void(bool connected, const std::string& problem)> connectionChanged;
        std::function<void(bool live)> liveChanged;
        // The server no longer takes the session. Polling has stopped, the lists stay, nothing is sent again.
        std::function<void(const std::string& why)> sessionEnded;
    };

    FleetClient(io::Scheduler& scheduler, io::HttpClient& http);
    ~FleetClient();
    FleetClient(const FleetClient&) = delete;
    FleetClient& operator=(const FleetClient&) = delete;

    void setListener(Listener l) { m_listener = std::move(l); }

    // https, or http to localhost (tests, local servers). Returns an empty string when accepted, else why not.
    std::string setServer(const std::string& base, const std::string& adminToken);
    // The same with someone signed in; a company sign-in is renewed in time on the way to the next request.
    std::string setSession(const std::string& base, const Session& session);

    const std::string& token() const { return m_token; }

    bool configured() const { return !m_base.empty() && !m_token.empty(); }

    const std::string& server() const { return m_base; }

    // `every`: without a line. With one the lists are still asked for now and then, in case a hint was lost.
    void startPolling(std::chrono::milliseconds every = std::chrono::milliseconds(15000));
    void stopPolling();
    // Calls `changed` when the server says that one of the topics (LiveChannel.h in the server) did. Returns what
    // unwatch() takes.
    using WatchId = std::uint64_t;
    WatchId watch(std::vector<std::string> topics, std::function<void()> changed);
    void unwatch(WatchId id);

    // Whether the server says by itself what changed, and how it does.
    bool live() const { return m_line && m_line->up(); }

    std::optional<live::Transport> transport() const { return m_line ? m_line->transport() : std::nullopt; }

    static constexpr std::chrono::milliseconds kSafetyNet{ 60000 };
    void refresh();
    bool settled() const; // no list is being asked for, or due
    // `path` is absolute ("/admin/rules"); the answer's body is {} unless it is a JSON object.
    void request(const std::string& method, const std::string& path, const std::string& body, Callback done);

    // A GET that a timer makes, not a person: it does not keep an unattended session alive, unless someone has just
    // used the program (noteActivity).
    void poll(const std::string& path, Callback done) { ask("GET", path, {}, true, std::move(done)); }

    void noteActivity() { m_lastInput = Clock::now(); }

    const base::Json& machines() const { return m_machines; } // GET /admin/machines

    const base::Json& compliance() const { return m_compliance; } // GET /admin/compliance

    const base::Json& fleet() const { return m_fleet; } // GET /admin/fleet (versions, failures, rollouts)

    const base::Json& commands() const { return m_commands["commands"]; } // GET /admin/commands

    const base::Json& commandsAnswer() const { return m_commands; } // ...with what else it says ("kept_days")

    bool connected() const { return m_connected; }

    const std::string& problem() const { return m_problem; } // why not connected ("" when connected or never tried)

    std::optional<base::TimePoint> updated() const { return m_updated; }

private:
    // One of the four lists: how it is asked for, and when it was.
    struct List
    {
        const char* topic;
        const char* path;
        const char* key;
        base::Json FleetClient::* into;
        std::function<void()> Listener::* changed;
    };

    struct Pace
    {
        explicit Pace(io::Scheduler& s)
            : soon(s)
        {}

        io::Timer soon;
        std::optional<std::chrono::steady_clock::time_point> asked;
        std::chrono::steady_clock::duration took{};
        bool inFlight = false;
        bool again = false;
    };

    struct Watch
    {
        std::vector<std::string> topics;
        std::function<void()> changed;
    };

    // Requests in flight that end this session and give another one. Until they are answered, a 401 to anything else
    // says nothing yet: the server may have ended the old session already, and the new one is still on its way.
    struct Replacing
    {
        int open = 0;
        std::optional<base::Json> doubt; // what such a 401 said
    };

    static bool replacesSession(const std::string& path);
    static const std::vector<List>& lists();
    void fetch(std::size_t list);
    void forgetLists();
    void fetchSoon(std::size_t list);
    void fetched(std::size_t list, int status, const base::Json& body);
    void openLine();
    void heard(const live::Topics& changed);
    void lineChanged(bool up);
    std::vector<std::string> topics() const;
    void ask(const std::string& method, const std::string& path, const std::string& body, bool background,
             Callback done);
    void send(const std::string& method, const std::string& path, const std::string& body, bool background,
              Callback done);
    void renew();
    void renewed(int status, const base::Json& b);                    // the answer to that
    void answered(int status, const base::Json& body, bool replaces); // by the server, to who is signed in now
    void refused(const base::Json& body);
    void noteStatus(int status);
    void setConnected(bool ok, const std::string& problem);

    using Clock = std::chrono::steady_clock;
    io::Scheduler& m_scheduler;
    io::HttpClient& m_http;
    ApiCalls m_calls;
    io::Timer m_timer;
    std::chrono::milliseconds m_every{ 15000 };
    std::vector<std::unique_ptr<Pace>> m_paces;
    std::map<WatchId, Watch> m_watches;
    WatchId m_nextWatch = 1;
    std::string m_base;
    std::string m_token;
    bool m_person = false;                      // m_token is a session, not the shared token
    std::optional<Clock::time_point> m_renewAt; // ask the server to renew before the next request from then on
    bool m_renewing = false;
    std::shared_ptr<Replacing> m_replacing = std::make_shared<Replacing>(); // of this sign-in
    std::optional<Clock::time_point> m_lastInput;
    std::vector<std::function<void()>> m_held; // requests waiting for that
    base::Json m_machines = base::Json::Array();
    base::Json m_commands = base::Json::Object(); // empty until the first answer
    base::Json m_compliance = base::Json::Object();
    base::Json m_fleet = base::Json::Object();
    std::optional<base::TimePoint> m_updated;
    bool m_connected = false;
    std::string m_problem;
    Listener m_listener;
    std::unique_ptr<live::Line> m_line; // null when not started
};

} // namespace updraft::fleet_client
