// +--------------------------------------------------------------------------------------------------+
// | File:        TerminalBroker.h                                                                    |
// | Description: Terminals from signed terminal commands: a shell as the agent's own account, for    |
// |              the console whose key the command names.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/Export.h"
#include "updraft/agent/MachineIdentity.h"
#include "updraft/agent/ScriptChunk.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Command.h"
#include "updraft/io/Scheduler.h"
#include "updraft/sealed/Link.h"
#include "updraft/terminal/HostSession.h"

#include <functional>
#include <memory>
#include <string>

namespace updraft::agent
{

// Makes the agent's connection to the relay; the program that hosts the engine supplies it, so this library needs no
// WebSocket client of its own.
using RelayConnector = std::function<std::unique_ptr<sealed::Link>(const std::string& relay, const std::string& session,
                                                                   const std::string& ticket)>;

// Terminals from signed terminal commands: a shell as the agent's own account, for the console whose key the command
// names. Off until the owner's terminal.enabled. One at a time.
class UPDRAFT_AGENT_EXPORT TerminalBroker
{
public:
    struct Options
    {
        AgentConfig::Terminal config;
        std::string reportUrl;                     // the relay must be on the fleet server's host
        std::string machineId;                     // hashed, as reports carry it
        const MachineIdentity* identity = nullptr; // signs each session's handshake; outlives this
        std::function<std::string(const std::string& session)> ticket = {}; // for the relay: it came with the command
        std::function<bool()> twoPeople = []
        {
            return false;
        }; // whether the trust file wants two people for anything
        RelayConnector connect = {};
        terminal::HostSession::Options session = {}; // tests: shorter limits
    };

    struct Host
    {
        std::function<void(const std::string& id, const std::string& outcome, const std::string& code)> result; // final
        std::function<void(const std::string& id, const ScriptChunk&)> chunk; // one line of output: how it went
        std::function<void(const std::string& level, const std::string& message)> log; // the machine's history
        std::function<void(const std::string& text)> notice; // for whoever sits at the machine
    };

    TerminalBroker(io::Scheduler& scheduler, Options options, Host host);
    ~TerminalBroker(); // ends the terminal
    TerminalBroker(const TerminalBroker&) = delete;
    TerminalBroker& operator=(const TerminalBroker&) = delete;

    // "" when the agent is joining the relay for it, else why not: terminal-off, cosign, relay-host, busy, unsupported,
    // no-shell or key.
    std::string start(const fleet::Command& c, const fleet::ApprovedBy& by);

    bool active() const { return m_session != nullptr; }

private:
    std::string refusal(const fleet::Command& c) const;
    std::string open(const fleet::Command& c);
    void onLive();
    void onEnded(const terminal::HostSession::Summary& s);
    void later(int turn, std::function<void()> f); // any thread: on the engine's, unless that session is over by then

    io::Scheduler& m_scheduler;
    Options m_opt;
    Host m_host;
    std::string m_id;
    std::string m_who;
    std::shared_ptr<int> m_turn =
        std::make_shared<int>(0); // the session's number; outlives this object in what is posted
    std::unique_ptr<terminal::HostSession> m_session;
};

} // namespace updraft::agent
