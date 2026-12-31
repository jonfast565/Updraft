// +--------------------------------------------------------------------------------------------------+
// | File:        PackageRunner.h                                                                     |
// | Description: Runs signed packages commands one at a time on a worker thread, saving those that   |
// |              wait.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Signed packages commands, one at a time on a worker thread, the rest waiting in order (saved, so a restart keeps
// them). It also takes the agent's own guest-tools installs. It touches only packages that Options::granted says yes
// to.

#include "updraft/agent_config/OsPackagesConfig.h"
#include "updraft/agent_config/OsUpdatesConfig.h"
#include "updraft/agent_work/Export.h"
#include "updraft/agent_work/PackageJob.h"
#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/io/Scheduler.h"
#include "updraft/machine_facts/UpdateHolds.h"
#include "updraft/os_packages/PackageManager.h"

#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_AGENT_WORK_EXPORT PackageRunner
{
public:
    static constexpr std::size_t kMaxWaiting = 16;
    static constexpr const char* kPins = "packages.pins"; // where the state database has what savePins was given

    struct Host
    {
        std::function<void(const std::string& commandId, const ScriptChunk&)> chunk;
        std::function<void(const std::string& commandId, const PackageJob::Result&)> result; // final
        std::function<void(const std::string& stateJson)> save;
        std::function<void(const std::string& holdsJson)> saveHolds;
        std::function<void(const std::string& pinsJson)> savePins;
        std::function<void(const std::string& level, const std::string& message)> log;
        // A signed command has installed, updated or removed these; the agent's own work says so to `done`.
        std::function<void(const fleet::Packages&, const PackageJob::Result&)> changed;
    };

    struct Options
    {
        std::function<bool(const std::string& name)>
            granted; // whether a package may be touched at all; empty: none may
        OsPackagesConfig config;
        OsUpdatesConfig updates;
        OsUpdates::Os os = OsUpdates::here();
        bool root = false;             // the agent runs as root (or SYSTEM)
        std::vector<std::string> dirs; // "" = each backend's own folders; tests set it
        std::size_t maxOutput = 1024 * 1024;
        std::string holds; // what saveHolds was given last
        std::string pins;  // what savePins was given last
    };

    PackageRunner(io::Scheduler& scheduler, Options options, Host host);
    ~PackageRunner();
    PackageRunner(const PackageRunner&) = delete;
    PackageRunner& operator=(const PackageRunner&) = delete;

    // "" or why not: packages-off, no-manager, needs-system, needs-user, not-granted, remove-off, upgrade-off,
    // os-updates-off, version, pinned (the policy decides about its version), busy; for Windows' updates also
    // windows-only, hold-off, hold-ended, hold-too-long, updates-held (all are held back: release them, or name the
    // ones to install).
    // `ownYes`: the owner's settings allow these packages themselves, no grant is asked for.
    std::string refusal(const fleet::Packages& packages, bool ownYes = false) const;
    // Runs it now or after the ones before it; false when refused.
    bool start(const std::string& id, const fleet::Packages& packages);

    // The agent's own work (a package product, guest tools) in the same line: never saved, `done` gets the result.
    struct Extras
    {
        enum class Pin
        {
            AsItIs, // what the agent held before is held afterwards, too
            Hold,
            LetGo
        };
        bool refreshFirst = false;
        bool downgrade = false;
        bool ownYes = false;   // the owner's settings allow these packages themselves: no grant is asked for
        bool byPolicy = false; // the policy's own work, which may change what it pins
        Pin pin = Pin::AsItIs;
        bool holdsOnly = false; // changes the holds and installs nothing
        std::vector<std::string> healthCheck;
        int healthCheckTimeoutMs = 60000;
        // Asked when its turn comes, if it had to wait: others may have changed the same package. "" or why it doesn't
        // run after all.
        std::function<std::string(Extras&)> again;
    };

    using Done = std::function<void(const PackageJob::Result&)>;
    bool submit(const std::string& label, const fleet::Packages& packages, Extras extras, Done done);
    bool holdsLabel(const std::string& label) const;
    bool waits(const std::string& id) const;

    bool runs(const std::string& id) const { return m_running && m_running->id == id; }

    // A command still waiting: taken out of the line (reported as failed, "cancelled"), or held there and let go again.
    // A running one is not touched: a package manager stopped part-way can leave the system half changed.
    bool remove(const std::string& id);
    bool hold(const std::string& id, bool held);
    bool held(const std::string& id) const;
    // Lifts Windows holds that are over (or that the owner no longer allows) and renews the others, which Windows
    // forgets when it gets a newer revision of an update. At most every kUpkeep.
    void upkeep(base::TimePoint now);
    static constexpr std::chrono::hours kUpkeep{ 6 };

    const UpdateHolds& holds() const { return m_holds; }

    // The packages the agent holds at their version, by its own notes. A hold that a person set isn't one of them.
    const std::set<std::string>& pins() const { return m_pins; }

    // Lifts these holds, also when the owner has turned packages off since. Others than its own are left alone.
    void letGo(const std::set<std::string>& names);
    static std::set<std::string> readPins(const std::string& pinsJson);

    bool idle() const { return !m_running && m_waiting.empty(); }

    // The saved state: waiting commands run again; one that was running when the agent stopped is reported as failed
    // (interrupted): what it did is not known.
    void resume(const std::string& stateJson);
    // Every command id in a saved state (running or waiting), for when the owner has turned os_packages off since.
    static void abandon(const std::string& stateJson, const std::function<void(const std::string& id)>& each);

    const os_packages::PackageManager* manager() const { return m_manager; } // null: this system has none

    static bool isRoot();

private:
    struct Entry
    {
        std::string id;
        fleet::Packages packages;
        Extras extras;
        Done done;         // set for the agent's own work
        bool held = false; // paused by a signed command; not saved, so a restart lets it go
        bool upkeep = false;
        bool waited = false;
    };

    std::string packageRefusal(const fleet::Packages& p, const Extras& extras) const;
    void claimPins(const Entry& e);
    void settlePins(const Entry& e, const PackageJob::Result& r);
    void savePins() const;
    std::string systemUpdateRefusal(const fleet::Packages& p) const;
    void beginHolds(const Entry& e, PackageJob::Options* o);
    void endHolds(const Entry& e, bool applied);
    void runNext();
    bool runsStill(); // it waited, and may be wanted no longer: then it ends here, and says why
    PackageJob::Options jobOptions(const Entry& entry) const;
    void sayStarted(const Entry& entry) const;
    void postChunk(const std::shared_ptr<bool>& alive, const std::string& id, const ScriptChunk& chunk);
    void resumeWaiting(const base::Json& saved);
    void onDone(const std::string& id, const PackageJob::Result& r);
    void save() const;

    io::Scheduler& m_scheduler;
    Options m_opt;
    Host m_host;
    const os_packages::PackageManager* m_manager;
    std::deque<Entry> m_waiting;
    std::optional<Entry> m_running;
    std::set<std::string> m_pins; // written down before the hold is set, so that it is known whose it is
    UpdateHolds m_holds;
    UpdateHolds m_holdsBefore;
    std::optional<base::TimePoint> m_upkeptAt;
    std::thread m_worker;
    std::atomic<bool> m_cancel{ false };
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::agent
