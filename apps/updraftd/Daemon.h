// +--------------------------------------------------------------------------------------------------+
// | File:        Daemon.h                                                                            |
// | Description: The agent's process: its command line, and the run loop it serves IPC and updates   |
// |              on.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Enrollment.h"
#include "updraft/agent/FleetByCode.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_sessions/SessionAccess.h"
#include "updraft/base/CommandLine.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/Proxy.h"

#include <functional>

using namespace updraft;
using namespace updraft::agent;

// The agent's process: its command line, and the run loop it serves IPC and updates on.
class Daemon
{
public:
    static int main(int argc, char** argv);

private:
    static constexpr int kRestartCode = 75; // self-update: the service manager starts the new binary
    static constexpr int kReload = -1;      // new settings: this process starts the agent again
    static constexpr std::size_t kMaxConfigBytes = 1 << 20;

    static base::CommandLine commandLine();
    static int command(const base::CommandLine& c, const std::string& name);
    static int prepareState(const base::CommandLine& c);
    static std::string configFile(const base::CommandLine& c); // --config, else where the installers put it
    static bool joinFleet(const updraft::agent::AgentConfig& cfg, const std::string& code, std::string* why);
    // Runs a loop with a client for it until `work` says that it is done.
    using Online = std::function<void(io::EventLoop& loop, io::HttpClient& http, std::function<void()> done)>;
    static void online(const std::optional<io::Proxy>& proxy, const Online& work);
    static std::optional<updraft::agent::FleetByCode::Found> findFleet(const Enrollment::Request& request,
                                                                       std::string* why);
    static int enroll(const base::CommandLine& c, Scope scope);
    static int fingerprint(const std::string& configPath);
    static updraft::agent::RelayConnector relayFor(const updraft::agent::AgentConfig& c);
    static int runService(const std::string& configPath, bool underScm);

    // One life of the agent after another, in the same process.
    struct Lives
    {
        bool first = true;
        bool ownFile = false;
        std::string good;
        std::string undone;
    }; // ownFile: started again for a change made here; good: the file it last ran with

    static int serveOn(io::EventLoop& loop, const std::string& configPath);
    static bool serve(io::EventLoop& loop, const std::string& configPath, Lives* lives, int* code, std::string* why);
    static bool putBack(const std::string& configPath, Lives* lives, const std::string& why);
    static void keepLogSmall(io::EventLoop& loop);
};
