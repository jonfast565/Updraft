// +--------------------------------------------------------------------------------------------------+
// | File:        MachineReports.h                                                                    |
// | Description: What this machine tells its fleet about itself, each when it changed or is due:     |
// |              telemetry, disks, the operating system's settings, accounts, how to wake it, and    |
// |              which trust file it has.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Json.h"
#include "updraft/base/SystemStats.h"
#include "updraft/base/Time.h"
#include "updraft/io/Scheduler.h"
#include "updraft/machine_care/AccountKeeper.h"
#include "updraft/machine_facts/BackgroundFact.h"
#include "updraft/machine_facts/PostureRunner.h"
#include "updraft/machine_facts/TelemetryCollector.h"
#include "updraft/model/DiskReport.h"
#include "updraft/model/SystemReport.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace updraft
{

class StateDb;

}

namespace updraft::agent
{

// What this machine tells its fleet about itself, each when it changed or is due: telemetry, disks, the operating
// system's settings, accounts, how to wake it, and which trust file it has. What is slow to find out is collected in
// the background. What the owner switched off goes once more, empty, so that the server forgets it.
class UPDRAFT_AGENT_EXPORT MachineReports
{
public:
    struct Host
    {
        std::function<void(const base::Json&)> queue;
        std::function<std::string()> machine;                              // what reports call it
        std::function<base::Json()> trust;                                 // whom it believes
        std::function<void(TelemetryCollector::Inputs*)> facts;            // packages, virtual machines, held updates
        std::function<std::optional<SystemReport::States>()> systemStates; // none before the first look
    };

    struct Collect
    {
        PostureRunner::Collect posture; // empty: the machine's own
        BackgroundFact<DiskReport>::Collect disks;
        AccountKeeper::Make accounts;
    };

    MachineReports(const AgentConfig& config, StateDb& db, io::Scheduler& scheduler, Host host, Collect collect);

    void all();
    void telemetry(); // report.telemetry, report.posture: scalar facts, at most once per check interval
    void system();
    void trust();
    void accountsChanged();                      // they are read again and told
    void happened(const SystemReport::Event& e); // goes with the next report on the system

private:
    bool on() const { return !m_config.report.url.empty(); }

    bool postureReady(base::TimePoint now); // false while it is being collected; the report waits for it
    std::chrono::minutes interval() const;
    void disks();
    void accounts();
    void wake();
    bool told(const std::string& report, const std::string& sig,
              base::TimePoint now) const; // the same, less than a day ago
    void remember(const std::string& report, const std::string& sig, base::TimePoint now);
    std::string signatureOf(const base::Json& json) const;
    base::Json about(const char* type) const;

    const AgentConfig& m_config;
    StateDb& m_db;
    io::Scheduler& m_scheduler;
    Host m_host;
    Collect m_collect;
    base::TimePoint m_startedAt = base::Time::now();
    base::SystemStats::CpuTimes m_cpuBefore;   // the load is measured between two reports, so the first one has none
    std::vector<SystemReport::Event> m_events; // not reported yet
    DiskReport m_disksBefore;                  // the last that was sent
    std::unique_ptr<PostureRunner> m_posture;
    std::unique_ptr<BackgroundFact<DiskReport>> m_disks;
    std::unique_ptr<BackgroundFact<AccountReport>> m_accounts;
};

} // namespace updraft::agent
