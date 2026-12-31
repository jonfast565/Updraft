// +--------------------------------------------------------------------------------------------------+
// | File:        FleetSide.h                                                                         |
// | Description: The agent's side of its fleet: the line to the server and all that goes over it.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../start/RunningParts.h"
#include "CommandInbox.h"
#include "CommandResults.h"
#include "FleetLink.h"
#include "MachineState.h"
#include "NearbyDesk.h"
#include "SettingsRounds.h"
#include "SystemDesk.h"
#include "updraft/agent/Catalogue.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/CommandDesk.h"
#include "updraft/agent/MachineAccess.h"
#include "updraft/agent/PolicyDesk.h"
#include "updraft/agent/ReleaseDesk.h"
#include "updraft/agent/SoftwareDesk.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent/Voice.h"
#include "updraft/agent/WorkControl.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/InstallDesk.h"
#include "updraft/base/Json.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/Scheduler.h"
#include "updraft/state/StateDb.h"

#include <memory>

namespace updraft::agent
{

class Rounds;

// The agent's side of its fleet: the line to the server and all that goes over it. It hands out what the server
// answers, and gathers what the server is told.
class FleetSide
{
public:
    // Pointers: the engine makes these parts after this one.
    struct Around
    {
        AgentConfig& config; // a code that was used is taken out of it
        StateDb& db;
        Voice& voice;
        io::Scheduler& scheduler;
        io::HttpClient& http; // the host's own: what is on its way outlives a check
        const MachineAccess& access;
        TrustKeeper& trust;
        Rounds& rounds;
        const CommandDesk& commands;
        const RunningParts& parts;
        const std::unique_ptr<Catalogue>& catalogue;
        const std::unique_ptr<PolicyDesk>& policy;
        const std::unique_ptr<InstallDesk>& installs;
        const std::unique_ptr<ReleaseDesk>& releases;
        const std::unique_ptr<WorkControl>& work;
    };

    explicit FleetSide(const Around& around);
    FleetSide(const FleetSide&) = delete;
    FleetSide& operator=(const FleetSide&) = delete;

    void connect(SoftwareDesk& software); // which needs the settings of this one first

    void report(); // the machine as a whole, when something of it changed

    FleetLink& link() const { return *m_link; }

    CommandResults& results() const { return *m_results; }

    NearbyDesk& nearby() const { return *m_nearby; }

    CommandInbox& inbox() const { return *m_inbox; }

    MachineState& state() const { return *m_state; }

    SystemDesk& system() const { return *m_system; }

    SettingsRounds& settingsRounds() const { return *m_settingsRounds; }

    const std::unique_ptr<CentralSettings>& settings() const { return m_settings; }

private:
    void makeLink();
    void makeSettings();
    void answered(const base::Json& answer);
    void trustTaken(bool newer);
    bool idle() const; // the agent may start anew with other settings

    const Around m_around;
    const RunningParts& m_parts;
    SoftwareDesk* m_software = nullptr;
    std::unique_ptr<FleetLink> m_link;
    std::unique_ptr<CommandResults> m_results;
    std::unique_ptr<NearbyDesk> m_nearby;
    std::unique_ptr<CommandInbox> m_inbox;            // the commands in the server's answers
    std::unique_ptr<MachineState> m_state;            // what the fleet is told of this machine
    std::unique_ptr<CentralSettings> m_settings;      // what the fleet decided for this machine
    std::unique_ptr<SystemDesk> m_system;             // keeps the operating system as set
    std::unique_ptr<SettingsRounds> m_settingsRounds; // new settings, until they count
};

} // namespace updraft::agent
