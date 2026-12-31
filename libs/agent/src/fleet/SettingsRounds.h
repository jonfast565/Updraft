// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsRounds.h                                                                    |
// | Description: New settings, from the fleet or from this machine's own file: the agent starts anew |
// |              with them once it is idle, and goes back to the ones before when the server can't   |
// |              be reached with them.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Json.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"

#include <chrono>
#include <functional>

namespace updraft::agent
{

class CentralSettings;
class FleetLink;
class SystemDesk;
class TrustKeeper;
class Voice;

// New settings, from the fleet or from this machine's own file: the agent starts anew with them once it is idle, and
// goes back to the ones before when the server can't be reached with them.
class SettingsRounds
{
public:
    struct Around
    {
        const AgentConfig& config;
        Voice& voice;
        io::Scheduler& scheduler;
        TrustKeeper& trust;
        FleetLink& link;
        CentralSettings& settings;
        SystemDesk& system;
    };

    SettingsRounds(const Around& around, std::function<bool()> idle); // idle: the agent may start anew now

    void begin();
    bool answered(const base::Json& answer); // the server's: true when other software is assigned than before
    void ownFileChanged();

    bool waits() const { return m_reloadWanted; }

    void setEvery(std::chrono::milliseconds every) { m_settingsEvery = every; }

private:
    void round(); // tries the server again while settings are on trial, and goes back when it stays away
    void reached();
    void reloadSoon();
    void reloadWhenIdle(); // "reloadPending": the host starts the agent anew with its new settings

    const AgentConfig& m_config;
    Voice& m_voice;
    io::Scheduler& m_scheduler;
    TrustKeeper& m_trust;
    FleetLink& m_link;
    CentralSettings& m_settings;
    SystemDesk& m_system;
    std::function<bool()> m_idle;
    io::Timer m_settingsTimer; // new settings are on trial, or wait for the agent to be idle
    std::chrono::milliseconds m_settingsEvery{ 5 * 60 * 1000 };
    int m_settingsRounds = 0;
    bool m_reloadWanted = false;
    bool m_ownFileChanged = false; // by somebody here: the reload is no start that counts for the fleet's settings
};

} // namespace updraft::agent
