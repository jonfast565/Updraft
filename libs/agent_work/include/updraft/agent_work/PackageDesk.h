// +--------------------------------------------------------------------------------------------------+
// | File:        PackageDesk.h                                                                       |
// | Description: The packages of the operating system, for the fleet's commands and for the products |
// |              that are such packages: the runner of the package manager, while the owner allows   |
// |              it, and what it keeps in the state database.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_run/CommandReports.h"
#include "updraft/agent_work/Export.h"
#include "updraft/agent_work/PackageJob.h"
#include "updraft/agent_work/PackageProducts.h"
#include "updraft/agent_work/PackageRunner.h"
#include "updraft/fleet/Command.h"
#include "updraft/io/Scheduler.h"
#include "updraft/rule_lang/Packages.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft
{

class StateDb;

}

namespace updraft::agent
{

// The packages of the operating system, for the fleet's commands and for the products that are such packages: the
// runner of the package manager, while the owner allows it, and what it keeps in the state database.
class UPDRAFT_AGENT_WORK_EXPORT PackageDesk
{
public:
    struct Host
    {
        std::function<bool(const std::string& name)> granted; // whether the catalogue lets it in
        std::function<std::vector<ProductConfig>()> products; // those that are packages of the system
        decltype(PackageRunner::Host::changed) changed;
        decltype(PackageProducts::Host::installed) installed;
        decltype(PackageProducts::Host::mayGoBack) mayGoBack;
        decltype(PackageProducts::Host::log) record; // always kept
        std::function<void(const std::string& level, const std::string& text)> log;
    };

    // `dirs`: where the package manager's tools are looked for; empty for the system's own places
    PackageDesk(const AgentConfig& config, StateDb& db, io::Scheduler& scheduler, CommandReports& reports,
                std::vector<std::string> dirs, Host host);

    void begin(); // and goes on with what was waiting when the agent stopped
    std::string refusal(const fleet::Packages& packages) const; // packages-off, os-updates-off or the runner's reason
    bool start(const fleet::Command& command);
    void report(const std::string& commandId, const PackageJob::Result& result); // its final result

    PackageRunner* runner() const { return m_runner.get(); } // null while there is nothing for it to do

    PackageProducts* products() const { return m_products.get(); } // null while the owner allows neither kind

private:
    void abandon(const std::string& saved);
    PackageRunner::Options options(const std::string& holds);
    PackageRunner::Host runnerHost();
    PackageProducts::Host productsHost();
    void installGuestTools();

    const AgentConfig& m_config;
    StateDb& m_db;
    io::Scheduler& m_scheduler;
    CommandReports& m_reports;
    std::vector<std::string> m_dirs;
    Host m_host;
    std::unique_ptr<PackageRunner> m_runner;
    std::unique_ptr<PackageProducts> m_products; // after the runner it uses
};

} // namespace updraft::agent
