// +--------------------------------------------------------------------------------------------------+
// | File:        FilesBroker.h                                                                       |
// | Description: This machine's files for the console whose key a signed files command names.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/MachineFiles.h"
#include "updraft/agent_sessions/Export.h"
#include "updraft/agent_sessions/SessionBroker.h"
#include "updraft/file_session/HostSession.h"

#include <memory>
#include <string>

namespace updraft::agent
{

// This machine's files for the console whose key a signed files command names. Off until the owner's files.enabled, and
// to look at and get only until files.change. One at a time. What was asked for is the machine's from then on
// (MachineFiles), and ends up in the history there.
class UPDRAFT_AGENT_SESSIONS_EXPORT FilesBroker : public SessionBroker
{
public:
    struct Options
    {
        SessionAccess access;
        MachineFiles& files;
        session::HostLine::Limits limits = {}; // tests: shorter ones
    };

    FilesBroker(io::Scheduler& scheduler, Options options, Host host);
    ~FilesBroker() override; // ends the session

    bool active() const override { return m_session != nullptr; }

private:
    std::string refusal(const fleet::Command& c) const override; // also files-off and files-change-off
    std::string open(const fleet::Command& c) override;

    std::string subject() const override { return "files"; }

    std::string asked() const override { return "asked for them"; }

    void onLive();
    void onEnded(const file_session::HostSession::Summary& s);

    MachineFiles& m_files;
    session::HostLine::Limits m_limits;
    std::unique_ptr<file_session::HostSession> m_session;
};

} // namespace updraft::agent
