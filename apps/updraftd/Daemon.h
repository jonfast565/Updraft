// +--------------------------------------------------------------------------------------------------+
// | File:        Daemon.h                                                                            |
// | Description: The agent's process: its command line, the service files it writes, and the run     |
// |              loop it serves IPC and updates on.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_sessions/SessionAccess.h"
#include "updraft/base/CommandLine.h"
#include "updraft/io/EventLoop.h"
#include "updraft/machine_care/ServiceSpec.h"
#include "updraft/state/StateDb.h"

#include <csignal>
#include <functional>
#if defined(UPDRAFT_WINDOWS_SUPPORT) && defined(_WIN32)
#define UPDRAFTD_SCM 1
#endif
#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace updraft;
using namespace updraft::agent;

// The agent's process: its command line, the service files it writes, and the run loop it serves IPC and updates on.
class Daemon
{
public:
    static int main(int argc, char** argv);
    // Installs the service, too.
    static int startService(const std::string& configPath, Scope scope);
    static int restartService(Scope scope);

private:
    static constexpr int kRestartCode = 75; // self-update: the service manager starts the new binary
    static constexpr int kReload = -1;      // new settings: this process starts the agent again
    static constexpr std::size_t kMaxConfigBytes = 1 << 20;

    static base::CommandLine commandLine();
    static int command(const base::CommandLine& c, const std::string& name);
    static int prepareState(const base::CommandLine& c);
    static std::string configFile(const base::CommandLine& c); // --config, else where the installers put it
    static bool joinFleet(const updraft::agent::AgentConfig& cfg, const std::string& code, std::string* why);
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
    static int runLoop(io::EventLoop& loop, const std::function<int()>& serve, bool underScm);
    static int installService(const std::string& configPath, Scope scope, bool remove);
    static bool openState(const std::string& configPath, StateDb* db, std::string* manager);
    static void letGoOfPackages(const std::string& configPath);
    static int heldPackages(const std::string& configPath); // those the agent holds at their version, one on each line
    static int writeService(Scope scope, const std::string& path, const std::string& text); // and says how to enable it
    static std::string serviceText(const ServiceSpec& s);
    static void watchSignals(io::EventLoop& loop);
    static void keepLogSmall(io::EventLoop& loop);
#ifndef _WIN32
    static bool daemonize(const std::string& pidfile);
    static inline int s_sigPipe[2] = { -1, -1 };

    static void onSignal(int)
    {
        const char c = 1;

        (void)!::write(s_sigPipe[1], &c, 1);
    }
#endif
};
