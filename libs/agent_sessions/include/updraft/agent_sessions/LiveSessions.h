// +--------------------------------------------------------------------------------------------------+
// | File:        LiveSessions.h                                                                      |
// | Description: The live sessions people have with this machine: its screen, a terminal, and the    |
// |              tools of the console.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/MachineIdentity.h"
#include "updraft/agent_run/CommandReports.h"
#include "updraft/agent_sessions/DeskBroker.h"
#include "updraft/agent_sessions/Export.h"
#include "updraft/agent_sessions/FilesBroker.h"
#include "updraft/agent_sessions/ManageBroker.h"
#include "updraft/agent_sessions/TerminalBroker.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/Abilities.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Command.h"
#include "updraft/io/Scheduler.h"
#include "updraft/manage/Machine.h"

#include <functional>
#include <map>
#include <memory>
#include <string>

namespace updraft::agent
{

struct AgentConfig;

// The live sessions people have with this machine: its screen, a terminal, and the tools of the console. Each kind has
// a broker while the owner allows it, and each session a pass for the relay, which the fleet server hands out.
class UPDRAFT_AGENT_SESSIONS_EXPORT LiveSessions
{
public:
    struct Host
    {
        std::function<std::string()> machine; // as reports call it
        decltype(DeskBroker::Host::trust) trust;
        std::function<bool()> twoPeople; // whether the fleet wants two people for anything
        std::function<void()> able;      // what the screen can do changed: the server is to hear of it
        std::function<void(const std::string& name, const base::Json& params)> event;  // for the windows
        std::function<void(const std::string& level, const std::string& text)> record; // always kept
        std::function<void(const std::string& level, const std::string& text)> log;
    };

    LiveSessions(const AgentConfig& config, const MachineIdentity& identity, io::Scheduler& scheduler,
                 CommandReports& reports, RelayConnector relay, manage::Machine::Make machine, MachineFiles* files,
                 Host host); // `files`: null while the owner's setting is off; outlives this

    void begin();
    // "" when it is under way, else why not
    std::string startDesk(const fleet::Command& command, const std::string& envelope, const fleet::ApprovedBy& by);
    std::string startTerminal(const fleet::Command& command, const fleet::ApprovedBy& by);
    std::string startManage(const fleet::Command& command, const fleet::ApprovedBy& by);
    std::string startFiles(const fleet::Command& command, const fleet::ApprovedBy& by);

    bool active() const;                  // somebody is in one
    void take(const base::Json& tickets); // {session: pass}, from the server's answer
    void describe(fleet::Abilities* out) const;

    DeskBroker* desk() const { return m_desk.get(); } // null while the owner's desktop setting is off

private:
    void startDeskBroker();
    SessionAccess access();
    SessionBroker::Host hostFor(const std::string& kind); // "terminal", "manage", "files"
    void startTerminalBroker();
    void startManageBroker();
    void startFilesBroker();
    std::string ticketFor(const std::string& session) const;

    static constexpr std::size_t kMaxTickets = 64;

    const AgentConfig& m_config;
    const MachineIdentity& m_identity;
    io::Scheduler& m_scheduler;
    CommandReports& m_reports;
    RelayConnector m_relay;
    manage::Machine::Make m_machine;
    MachineFiles* m_files;
    Host m_host;
    std::map<std::string, std::string> m_tickets; // session -> its pass for the relay
    std::unique_ptr<DeskBroker> m_desk;
    std::unique_ptr<TerminalBroker> m_terminal;
    std::unique_ptr<ManageBroker> m_manage;
    std::unique_ptr<FilesBroker> m_filesBroker;
};

} // namespace updraft::agent
