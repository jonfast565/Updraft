// +--------------------------------------------------------------------------------------------------+
// | File:        AgentService.h                                                                      |
// | Description: Facade: an AgentEngine plus its IPC endpoint.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/AgentEngine.h"
#include "updraft/agent/DeskEndpoint.h"
#include "updraft/agent/Export.h"
#include "updraft/agent/MessageEndpoint.h"
#include "updraft/agent/PortalEndpoint.h"
#include "updraft/agent/RestartEndpoint.h"
#include "updraft/agent/ServiceIo.h"
#include "updraft/agent/SettingsEndpoint.h"
#include "updraft/io/Proxy.h"
#include "updraft/io/Reactor.h"
#include "updraft/ipc/Server.h"
#include "updraft/manage/Machine.h"

#include <optional>

namespace updraft::agent
{

// Facade: an AgentEngine plus its IPC endpoint. This is what updraftd (and the tray app's embedded mode) hosts.
//   methods: status, listProducts, history, jobs, checkNow, pause, resume, install, rollback, approve,
//            launchInstaller, skip, cancel, setChannel, work, stopWork, pauseWork, resumeWork, stopFile, pauseFile,
//            resumeFile
//   events : every AgentEngine event (jobProgress, jobFinished, stateChanged, policyUpdated, log)
class UPDRAFT_AGENT_EXPORT AgentService
{
public:
    AgentService(AgentConfig config, ServiceIo io);
    virtual ~AgentService();
    AgentService(const AgentService&) = delete;
    AgentService& operator=(const AgentService&) = delete;

    bool start(std::string* err);

    AgentEngine& engine() { return m_engine; }

    ipc::Server& server() { return m_server; }

    // Read-only methods (and checkNow) are open to anyone who can connect; everything that changes what is installed or
    // when (install, rollback, setChannel, pause, resume, cancel, ...) needs root/Administrators or the agent's own
    // user.
    static std::string authorize(const std::string& method, const ipc::Peer& peer);
    // The config's explicit proxy for the host's HTTP client, if it names one.
    static std::optional<io::Proxy> proxyFor(const AgentConfig& config);

    void setDeskRetry(std::chrono::milliseconds every) { m_deskEvery = every; } // tests

    RestartEndpoint* restartEndpoint() { return m_restart.get(); }

    MessageEndpoint* messageEndpoint() { return m_messages.get(); }

    SettingsEndpoint* settingsEndpoint() { return m_settings.get(); }

    PortalEndpoint* portalEndpoint() { return m_portal.get(); }

    bool sharesDesktop() const { return m_desk != nullptr; }

    void setPeerLookup(ipc::Server::PeerLookup f) { m_server.setPeerLookup(std::move(f)); } // tests

private:
    static constexpr std::size_t kPerUser = 16;   // connections
    static constexpr std::size_t kAllUsers = 128; // several people can be signed in to one computer
    using Method = ipc::Reply (*)(AgentService& self, const base::Json& params);

    static std::string arg(const base::Json& p, const char* key);
    static base::Json single(const char* key, base::Json value);
    static int limit(const base::Json& p, int def);

    static const std::map<std::string, Method>& methods();
    ipc::Reply handle(const std::string& method, const base::Json& params);

    static ipc::Reply done(bool ok, const std::string& err) { return ok ? ipc::Reply::ok() : ipc::Reply::fail(err); }

    static ipc::Reply setChannel(AgentService& self, const base::Json& p);
    static ipc::Reply controlWork(AgentService& self, const base::Json& p, fleet::JobControl::Op op);
    static ipc::Reply controlFile(AgentService& self, const base::Json& p,
                                  fleet::JobControl::Op op); // the same, for whoever sits at this computer

    void openDesk();
    void openRestart();
    void openPortal();
    void openMessages();
    void openSettings();

    io::Reactor& m_reactor;
    io::Timer m_deskRetry; // the desktop socket could not be opened
    std::chrono::milliseconds m_deskEvery{ 30000 };
    std::string m_deskProblem;
    AgentEngine m_engine;
    ipc::Server m_server;
    std::unique_ptr<RestartEndpoint> m_restart;  // the person's side of a planned restart, while the owner has that on
    std::unique_ptr<MessageEndpoint> m_messages; // messages for the person here, while the owner has them on
    std::unique_ptr<SettingsEndpoint>
        m_settings;                           // its settings, for the window; always there when they come from a file
    std::unique_ptr<PortalEndpoint> m_portal; // "Get software", while the portal is on
    std::unique_ptr<DeskEndpoint> m_desk;     // the tray app's side of screen sharing, while the owner has it on
};

} // namespace updraft::agent
