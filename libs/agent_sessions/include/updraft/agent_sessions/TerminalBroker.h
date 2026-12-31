// +--------------------------------------------------------------------------------------------------+
// | File:        TerminalBroker.h                                                                    |
// | Description: Terminals from signed terminal commands: a shell as the agent's own account, for    |
// |              the console whose key the command names.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_sessions/Export.h"
#include "updraft/agent_sessions/SessionBroker.h"
#include "updraft/terminal/HostSession.h"

#include <memory>
#include <string>

namespace updraft::agent
{

// Terminals from signed terminal commands: a shell as the agent's own account, for the console whose key the command
// names. Off until the owner's terminal.enabled. One at a time.
class UPDRAFT_AGENT_SESSIONS_EXPORT TerminalBroker : public SessionBroker
{
public:
    struct Options
    {
        AgentConfig::Terminal config;
        SessionAccess access;
        terminal::HostSession::Options session = {}; // tests: shorter limits
    };

    TerminalBroker(io::Scheduler& scheduler, Options options, Host host);
    ~TerminalBroker() override; // ends the terminal

    bool active() const override { return m_session != nullptr; }

private:
    std::string refusal(const fleet::Command& c) const override; // also terminal-off
    std::string open(const fleet::Command& c) override;          // also no-shell

    std::string subject() const override { return "terminal"; }

    std::string asked() const override { return "asked for one"; }

    void onLive();
    void onEnded(const terminal::HostSession::Summary& s);

    Options m_opt;
    std::unique_ptr<terminal::HostSession> m_session;
};

} // namespace updraft::agent
