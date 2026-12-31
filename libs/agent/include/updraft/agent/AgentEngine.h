// +--------------------------------------------------------------------------------------------------+
// | File:        AgentEngine.h                                                                       |
// | Description: The update engine: polls the signed policy, resolves what each product should run,  |
// |              then executes install / update / rollback jobs one at a time through the phases     |
// |              resolve -> download -> verify -> preflight -> install -> health check -> commit (or |
// |              automatic rollback).                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/AgentAnswers.h"
#include "updraft/agent/AgentIo.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent/CommandDesk.h"
#include "updraft/agent/Export.h"
#include "updraft/agent/MachineAccess.h"
#include "updraft/agent/SoftwarePortal.h"
#include "updraft/agent/Voice.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/ScopedHttpClient.h"
#include "updraft/io/ScopedScheduler.h"
#include "updraft/model/SystemReport.h"
#include "updraft/state/StateDb.h"

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace updraft
{

class Trust;
class ReleaseSource;

}

namespace updraft::agent
{

class Catalogue;
class HomeUpdates;
class MessageKeeper;
class NearbyServer;
class PolicyDesk;
class ReleaseDesk;
class RestartKeeper;
class SelfService;
class SelfUpdate;
class Rounds;
class PartStarter;
class JobAftermath;
class FleetSide;
class SoftwareSide;
class ReleaseSide;
class PolicySide;
class SelfUpdateSide;
class InstallSide;
class CommandSide;
class SoftwareDesk;
class SoftwareIcons;
class TaskRunner;
class TrustKeeper;
class WorkControl;
class InstallGrants;
class InstallOrders;
struct RunningParts;
class DeskBroker;
class InstallDesk;

// The update engine: polls the signed policy, resolves what each product should run, then executes install /
// update / rollback jobs one at a time through the phases
//   resolve -> download -> verify -> preflight -> install -> health check -> commit  (or automatic rollback).
// Hostable by the daemon (updraftd) or in-process by the tray app. Single-threaded apart from the install
// phase, which runs the UDS interpreter on a worker thread with its own database connection.
class UPDRAFT_AGENT_EXPORT AgentEngine
{
public:
    AgentEngine(AgentConfig config, AgentIo io);
    virtual ~AgentEngine(); // tests derive from it
    AgentEngine(const AgentEngine&) = delete;
    AgentEngine& operator=(const AgentEngine&) = delete;

    // Opens the state db, repairs jobs interrupted by a crash (journal replay), arms the poll timer.
    bool start(std::string* err);

    void ownFileChanged(); // somebody here changed the settings: read them again when idle

    bool waitsWithSettings() const;

    SystemReport::States systemStates() const; // how the operating system's settings stand; empty while nothing is kept
    void checkNow();                           // fetch policy now, enqueue what it requires
    bool install(const std::string& product, const std::string& version,
                 std::string* err); // explicit target (install/update/downgrade)
    bool rollback(const std::string& product, const std::string& version,
                  std::string* err); // empty version = the previous one
    bool cancel(int jobId);
    // Ask-before-install (install_mode ask / download-only): a release that is downloaded and verified waits for
    // approve() ("now": install at once; "window": at the next maintenance window) or skip() (never this version).
    bool approve(const std::string& product, const std::string& version, const std::string& when, std::string* err);
    // A signed command accepted this licence for `product` (until the agent restarts); it adds to those of the grant.
    void acceptLicense(const std::string& product, const std::string& licence);

    const NearbyServer* nearbyServer() const; // while the owner shares the cache

    SoftwarePortal& portal() const; // what the catalogue offers this machine, for whoever sits at it

    const Catalogue& catalogue() const { return *m_catalogue; }

    const Chosen& chosen() const { return *m_chosen; }

    std::string machineId() const { return machineHash(); } // as the fleet server knows this machine

    // Obeys commands that have been verified. Those of the fleet get there through the CommandInbox, which has them
    // checked.
    const CommandDesk& commands() const { return m_commands; }

    TaskRunner* tasks();

    base::Json schedules() const; // [{id, name, next?}]: what runs by itself here, without `next` while it is paused

    MessageKeeper* messages(); // null while the owner's messages setting is off

    SelfService* selfService(); // from start() on

    RestartKeeper* restarts(); // null while the owner's restart setting is off

    Voice& voice() { return m_voice; } // its history, log and events

    base::TimePoint now() const { return m_voice.now(); }

    void note(const std::string& level, const std::string& message)
    {
        m_voice.log(level, {}, message);
    } // the host's own line in the history

    DeskBroker* deskBroker(); // null while the owner's desktop setting is off

    std::string machineHash() const; // what reports call this machine

    const Trust& trust() const;

    // Attended vendor installers: start the held, verified installer in the user's session (per-user agent only).
    bool launchInstaller(const std::string& product, const std::string& version, std::string* err);
    bool skip(const std::string& product, const std::string& version, std::string* err);
    // Looks at the stored policy again without a network check: used when a scheduled time or window arrives, and after
    // the user approves a release (also public so tests can drive time with setClock()).
    void reevaluate();
    void setPaused(bool paused); // pauses automatic work; manual jobs still run

    WorkControl& work() const; // stops, pauses and resumes what is under way, and lists it

    bool paused() const;

    MachineAccess& machine() { return m_access; } // before start(); tests: another one than this

    // Tests.
    void setClock(std::function<base::TimePoint()> now) { m_voice.setClock(std::move(now)); }

    void setSettingsInterval(std::chrono::milliseconds ms); // while settings are on trial, or wait
    // How often to look whether an application that keeps its update waiting was closed.
    void setOpenAppInterval(std::chrono::milliseconds ms);
    void setWindowOpener(std::function<std::string()> open);

    // Self-update: invoked (after the install and its health check) when this process must be restarted to run the
    // code it just installed. updraftd quits with exit code 75 so its service manager restarts it.
    void setRestartHook(std::function<void(const std::string& product)> hook);

    bool busy() const;

    base::Json status() const;
    base::Json products() const;         // an array
    base::Json history(int limit) const; // an array, newest first
    base::Json jobs(int limit) const;    // recent installs/updates/rollbacks with timing, newest first

    const AgentConfig& config() const { return m_config; }

    StateDb& db() { return m_db; }

    // Listeners, called on the engine's thread in the order they were added. An id removes one again.
    using EventListener = Voice::Listener; // jobProgress, jobFinished, log, ...

    int addEventListener(EventListener l) { return m_voice.listen(std::move(l)); }

    int addIdleListener(std::function<void()> l)
    {
        return m_voice.listenIdle(std::move(l));
    } // queue drained and no check in flight

    void removeListener(int id) { m_voice.removeListener(id); }

private:
    // steps of the constructor, in this order
    void makeCatalogue();
    void makeSoftware();
    void makeSource();
    void makeInstalls();
    void connectVoice();

    // steps of start(), in this order
    bool openState(std::string* err);
    void checkIdentity();
    bool restoreAccepted(std::string* err);
    static bool refused(std::string* err, const std::string& why); // always false, for the caller to return

    AgentAnswers answers() const;

    std::string dbPath() const { return m_config.stateDir + "/updraft.db"; }

    // In the order they are made; they go in the opposite one, after what the destructor ends.
    AgentConfig m_config;
    MachineAccess m_access;
    std::unique_ptr<io::ScopedScheduler>
        m_scheduler; // the host's scheduler: nothing posted runs after the engine is gone
    std::unique_ptr<io::ScopedHttpClient>
        m_http; // the host's client: calls still in flight are aborted with the engine
    GitHubClient m_client;
    std::unique_ptr<ReleaseSource> m_source; // GitHub (through m_client) or a static host
    mutable StateDb m_db;
    Voice m_voice;
    std::unique_ptr<RunningParts> m_parts;  // from start() on
    std::unique_ptr<Rounds> m_rounds;       // when to look, and what holds it back
    std::unique_ptr<HomeUpdates> m_home;    // of a machine without a fleet
    std::unique_ptr<TrustKeeper> m_trust;   // whose signatures count
    std::unique_ptr<Catalogue> m_catalogue; // what the fleet offers, and which of it is let in
    std::unique_ptr<Chosen> m_chosen;       // what of it was chosen for this machine
    std::unique_ptr<SoftwareIcons> m_icons; // the pictures of it that somebody looked at
    std::unique_ptr<FleetSide> m_fleet;     // the line to the fleet server, and what goes over it
    std::unique_ptr<SoftwareSide> m_softwareSide;
    std::unique_ptr<SoftwareDesk> m_software; // what this machine has and what the catalogue offers it
    std::unique_ptr<SelfUpdateSide> m_selfUpdateSide;
    std::unique_ptr<SelfUpdate> m_selfUpdate; // after the db and scheduler it uses
    std::unique_ptr<InstallOrders> m_orders;
    std::unique_ptr<InstallGrants> m_grants;
    std::unique_ptr<PartStarter> m_starter; // starts and ends m_parts
    std::unique_ptr<PolicySide> m_policySide;
    std::unique_ptr<PolicyDesk> m_policy; // looks at the update source
    std::unique_ptr<JobAftermath> m_aftermath;
    std::unique_ptr<InstallSide> m_installSide;
    std::unique_ptr<ReleaseSide> m_releaseSide;
    std::unique_ptr<InstallDesk> m_installs; // installs, updates, rolls back and removes, one job after the other
    std::unique_ptr<ReleaseDesk> m_releases; // which release this machine gets, and when
    std::unique_ptr<CommandSide> m_commandSide;
    CommandDesk m_commands;              // obeys the fleet's commands, once they are checked
    std::unique_ptr<WorkControl> m_work; // stops, pauses and resumes what the parts above do
};

} // namespace updraft::agent
