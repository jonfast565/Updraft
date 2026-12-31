// +--------------------------------------------------------------------------------------------------+
// | File:        Rounds.h                                                                            |
// | Description: When the agent looks at its update source, what it does with the policy it has, and |
// |              what holds automatic work back: a pause, the maintenance window, a network that     |
// |              costs money, its own update that isn't confirmed yet.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "start/RunningParts.h"
#include "updraft/agent/MachineAccess.h"
#include "updraft/agent/PolicyDesk.h"
#include "updraft/agent/ReleaseDesk.h"
#include "updraft/agent/SoftwareDesk.h"
#include "updraft/agent/Voice.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/InstallDesk.h"
#include "updraft/agent_install/SelfUpdate.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"
#include "updraft/model/Policy.h"

#include <chrono>
#include <memory>
#include <optional>
#include <random>
#include <string>

namespace updraft::agent
{

class FleetSide;

// When the agent looks at its update source, what it does with the policy it has, and what holds automatic work back:
// a pause, the maintenance window, a network that costs money, its own update that isn't confirmed yet.
class Rounds
{
public:
    // Pointers: the engine makes these parts after this one.
    struct Around
    {
        const AgentConfig& config;
        const MachineAccess& access;
        Voice& voice;
        io::Scheduler& scheduler;
        const RunningParts& parts;
        const std::unique_ptr<FleetSide>& fleet;
        const std::unique_ptr<SoftwareDesk>& software;
        const std::unique_ptr<SelfUpdate>& selfUpdate;
        const std::unique_ptr<PolicyDesk>& policy;
        const std::unique_ptr<InstallDesk>& installs;
        const std::unique_ptr<ReleaseDesk>& releases;
    };

    explicit Rounds(const Around& around);
    Rounds(const Rounds&) = delete;
    Rounds& operator=(const Rounds&) = delete;

    void open() { m_started = true; } // the state is there: checks may run

    void begin(); // the timers

    void checkNow();
    void checkSoon(); // on the next turn of the loop
    // The server said that there is something for this machine.
    void hinted(std::optional<std::chrono::steady_clock::time_point> check);
    void reevaluate(); // looks at the stored policy again, without the network
    void apply(const Policy& policy);
    void settled();        // the agent's own update is confirmed, or taken back
    void waitForClosing(); // an update waits until its application is closed

    void setPaused(bool paused);

    bool paused() const { return m_paused; }

    std::string deferralReason() const; // "" = automatic work may run now
    bool metered() const;               // the network costs money, and the owner wants to wait

    bool busy() const;
    void idleWhenDone(); // tells those who wait for it

private:
    void checkDue();
    void scheduleNext();
    void watchOpenApps();
    bool downloadsBlocked() const; // paused, or on a metered connection

    const AgentConfig& m_config;
    const MachineAccess& m_access;
    Voice& m_voice;
    io::Scheduler& m_scheduler;
    const RunningParts& m_parts;
    const std::unique_ptr<FleetSide>& m_fleet;
    const std::unique_ptr<SoftwareDesk>& m_software;
    const std::unique_ptr<SelfUpdate>& m_selfUpdate;
    const std::unique_ptr<PolicyDesk>& m_policy;
    const std::unique_ptr<InstallDesk>& m_installs;
    const std::unique_ptr<ReleaseDesk>& m_releases;
    io::Timer m_timer;
    io::Timer m_openTimer; // runs while an update waits for its application to be closed
    bool m_paused = false;
    std::string m_lastDeferral;
    std::mt19937 m_random
    {
        std::random_device{}()
    }; // poll jitter
    bool m_checkWhenSettled = false; // a check was due while the agent was still confirming its own update
    bool m_started = false;
};

} // namespace updraft::agent
