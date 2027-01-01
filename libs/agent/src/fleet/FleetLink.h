// +--------------------------------------------------------------------------------------------------+
// | File:        FleetLink.h                                                                         |
// | Description: This machine's line to its fleet server: its key, joining, what is on its way       |
// |              there, and the live line on which the server says that something waits.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Voice.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Json.h"
#include "updraft/discover_net/Seeker.h"
#include "updraft/files/Shelf.h"
#include "updraft/fleet/Abilities.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/Scheduler.h"
#include "updraft/state/StateDb.h"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace updraft::agent
{

class FileLine;
class Joining;
class MachineIdentity;
class ReportOutbox;
class ServerFinder;
class TrustKeeper;
class WakeLine;

// This machine's line to its fleet server: its key, joining, what is on its way there, and the live line on which the
// server says that something waits. What the answers mean is the host's to say.
class FleetLink
{
public:
    struct Around
    {
        AgentConfig& config; // a code that was used is taken out of it
        StateDb& db;
        Voice& voice;
        io::Scheduler& scheduler;
        io::HttpClient& http;
        TrustKeeper& trust;
        discover::Seeker::Ask seek; // for a server that moved
    };

    struct Host
    {
        std::function<base::Json::Object()> fields;      // so that the server knows which commands to send
        std::function<fleet::Abilities()> lacks;         // what no command can do here
        std::function<void(const base::Json&)> answered; // it took a report
        std::function<void(const base::Json&)> commands; // signed ones, not checked yet
        std::function<void(bool newer)> trustTaken;      // a trust file came
        std::function<bool()> mayListen;                 // not while the network costs money
        // There is something for this machine.
        std::function<void(std::optional<std::chrono::steady_clock::time_point> check)> hinted;
    };

    FleetLink(const Around& around, Host host);
    ~FleetLink();
    FleetLink(const FleetLink&) = delete;
    FleetLink& operator=(const FleetLink&) = delete;

    void join();   // with the code an installer left, or because someone ran `updraftd enroll` meanwhile
    void listen(); // with report.live

    void open();         // once it is known whom this machine trusts: to where the server was last
    void trustChanged(); // somebody may have been let go

    void queue(const base::Json& record); // and send it on the next turn of the loop
    void flush();
    void flushSoon();
    void renew(const base::Json& certificate); // the one the server sent along, and the key when it is due

    MachineIdentity& identity() const { return *m_identity; } // this machine's key, which signs what it sends

    ReportOutbox& outbox() const { return *m_outbox; }

    std::shared_ptr<files::Shelf> shelf(const std::string& command) const; // any thread

    std::string machine() const; // what reports call this machine

private:
    std::unique_ptr<ReportOutbox> makeOutbox();
    bool refused(const base::Json& answer);
    void tryNow(); // the network is another one, or the server is somewhere else

    AgentConfig& m_config;
    StateDb& m_db;
    Voice& m_voice;
    io::Scheduler& m_scheduler;
    io::HttpClient& m_sharedHttp;
    TrustKeeper& m_trust;
    Host m_host;
    std::unique_ptr<MachineIdentity> m_identity;
    std::unique_ptr<ServerFinder> m_finder;
    std::unique_ptr<Joining> m_joining;
    std::chrono::steady_clock::time_point m_joinNotBefore{}; // after a code that did not work
    std::string m_serverRefusal;                             // why the server turned the last request down, said once
    std::unique_ptr<ReportOutbox> m_outbox;
    std::shared_ptr<FileLine> m_files;
    std::unique_ptr<WakeLine> m_wake; // after the outbox it uses
};

} // namespace updraft::agent
