// +--------------------------------------------------------------------------------------------------+
// | File:        ManageBroker.h                                                                      |
// | Description: Services, processes and the log from signed manage commands, for the console whose  |
// |              key the command names.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_sessions/Export.h"
#include "updraft/agent_sessions/SessionBroker.h"
#include "updraft/manage/HostSession.h"

#include <memory>
#include <string>

namespace updraft::agent
{

// Services, processes and the log from signed manage commands, for the console whose key the command names. Off until
// the owner's manage.enabled, and to look at only until manage.control. One at a time. Each thing done is in the
// history; what was looked at is not: arguments and log lines may hold secrets.
class UPDRAFT_AGENT_SESSIONS_EXPORT ManageBroker : public SessionBroker
{
public:
    struct Options
    {
        AgentConfig::Manage config;
        SessionAccess access;
        manage::Machine::Make machine = {};        // empty: this one
        manage::HostSession::Options session = {}; // tests: shorter limits
    };

    ManageBroker(io::Scheduler& scheduler, Options options, Host host);
    ~ManageBroker() override; // ends the session

    bool active() const override { return m_session != nullptr; }

private:
    std::string refusal(const fleet::Command& c) const override; // also manage-off and manage-control-off
    std::string open(const fleet::Command& c) override;

    std::string subject() const override { return "services and logs"; }

    std::string asked() const override { return "asked for them"; }

    void onLive();
    void onActed(const manage::HostSession::Acted& a);
    void onEnded(const manage::HostSession::Summary& s);

    Options m_opt;
    std::unique_ptr<manage::HostSession> m_session;
};

} // namespace updraft::agent
