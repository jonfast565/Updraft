// +--------------------------------------------------------------------------------------------------+
// | File:        SystemDesk.h                                                                        |
// | Description: Keeps the operating system as the settings say (system.*), and knows whether that   |
// |              is so: new settings count only once the server was reached with them in place.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/SystemRunner.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/io/Scheduler.h"
#include "updraft/manage/Machine.h"
#include "updraft/model/SystemReport.h"

#include <memory>
#include <optional>

namespace updraft::agent
{

class CentralSettings;
class FleetLink;
class MachineReports;
class Voice;

// Keeps the operating system as the settings say (system.*), and knows whether that is so: new settings count only once
// the server was reached with them in place.
class SystemDesk
{
public:
    struct Around
    {
        const AgentConfig& config;
        Voice& voice;
        io::Scheduler& scheduler;
        FleetLink& link;
        const CentralSettings& settings;
        const std::unique_ptr<MachineReports>& reports;
        const manage::Machine::Make& machine;
    };

    explicit SystemDesk(const Around& around)
        : m_config(around.config),
          m_voice(around.voice),
          m_scheduler(around.scheduler),
          m_link(around.link),
          m_settings(around.settings),
          m_reports(around.reports),
          m_machine(around.machine)
    {}

    void setMake(SystemRunner::Make make) { m_make = std::move(make); } // tests: another machine than this

    void begin();

    void end() { m_system.reset(); }

    SystemReport::States states() const; // empty while nothing is kept

    // What the last pass left, reported or not.
    const SystemRunner* runner() const { return m_system.get(); } // while there is something to keep, or to put back

    bool proves() const; // that the server was reached with the new settings in place
    bool confirm();      // nothing is to be put back any more; false: that could not be written
    void settled();      // the settings are no longer on trial

private:
    SystemKeeper keeper(const SystemKeeper::Cancelled& cancelled) const;
    void looked();

    const AgentConfig& m_config;
    Voice& m_voice;
    io::Scheduler& m_scheduler;
    FleetLink& m_link;
    const CentralSettings& m_settings;
    const std::unique_ptr<MachineReports>& m_reports;
    const manage::Machine::Make& m_machine;
    SystemRunner::Make m_make; // empty: this machine
    std::unique_ptr<SystemRunner> m_system;
    std::optional<int> m_looked; // how many exchanges with the server had begun when the last pass was over
};

} // namespace updraft::agent
