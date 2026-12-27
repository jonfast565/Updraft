// +--------------------------------------------------------------------------------------------------+
// | File:        ManageBroker.h                                                                      |
// | Description: Services, processes and the log from signed manage commands, for the console whose  |
// |              key the command names.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/TerminalBroker.h"
#include "updraft/manage/HostSession.h"

namespace updraft::agent
{

// Services, processes and the log from signed manage commands, for the console whose key the command names. Off until
// the owner's manage.enabled, and to look at only until manage.control. One at a time. Each thing done is in the
// history; what was looked at is not: arguments and log lines may hold secrets.
class UPDRAFT_AGENT_EXPORT ManageBroker
{
public:
    struct Options
    {
        AgentConfig::Manage config;
        std::string reportUrl;                     // the relay must be on the fleet server's host
        std::string machineId;                     // hashed, as reports carry it
        const MachineIdentity* identity = nullptr; // signs each session's handshake; outlives this
        std::function<std::string(const std::string& session)> ticket = {};
        std::function<bool()> twoPeople = []
        {
            return false;
        }; // whether the trust file wants two people for anything
        RelayConnector connect = {};
        manage::Machine::Make machine = {};        // empty: this one
        manage::HostSession::Options session = {}; // tests: shorter limits
    };

    using Host = TerminalBroker::Host;
    ManageBroker(io::Scheduler& scheduler, Options options, Host host);
    ~ManageBroker(); // ends the session
    ManageBroker(const ManageBroker&) = delete;
    ManageBroker& operator=(const ManageBroker&) = delete;

    // "" when the agent is joining the relay for it, else why not: manage-off, manage-control-off, cosign, relay-host,
    // busy, unsupported or key.
    std::string start(const fleet::Command& c, const fleet::ApprovedBy& by);

    bool active() const { return m_session != nullptr; }

private:
    std::string refusal(const fleet::Command& c) const;
    std::string open(const fleet::Command& c);
    void onLive();
    void onActed(const manage::HostSession::Acted& a);
    void onEnded(const manage::HostSession::Summary& s);
    void later(int turn, std::function<void()> f);

    io::Scheduler& m_scheduler;
    Options m_opt;
    Host m_host;
    std::string m_id;
    std::string m_who;
    std::shared_ptr<int> m_turn = std::make_shared<int>(0);
    std::unique_ptr<manage::HostSession> m_session;
};

} // namespace updraft::agent
