#include "TelemetryStart.h"

#include "../fleet/SystemDesk.h"
#include "../software/ProductList.h"
#include "updraft/agent/Catalogue.h"
#include "updraft/agent/SoftwareDesk.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent_work/PackageDesk.h"
#include "updraft/agent_work/PackageRunner.h"
#include "updraft/agent_work/VmDesk.h"
#include "updraft/agent_work/VmRunner.h"
#include "updraft/machine_facts/OsUpdates.h"

#include <optional>
#include <utility>

namespace updraft::agent
{

std::unique_ptr<MachineReports> TelemetryStart::make(const PartContext& c, const Around& around,
                                                     MachineReports::Collect collect)
{
    MachineReports::Host host;

    host.queue = [&c](const base::Json& report)
    {
        c.link.queue(report);
    };

    host.machine = [&c]
    {
        return c.link.machine();
    };

    host.trust = [&trust = around.trust]
    {
        return trust.report();
    };

    host.facts = [&c, around](TelemetryCollector::Inputs* in)
    {
        facts(c, around, in);
    };

    host.systemStates = [&system = around.system]
    {
        const SystemRunner* runner = system.runner();

        return runner && runner->last() ? std::optional(runner->last()->states) : std::nullopt;
    };

    return std::make_unique<MachineReports>(c.config, c.db, c.scheduler, std::move(host), std::move(collect));
}

void TelemetryStart::facts(const PartContext& c, const Around& around, TelemetryCollector::Inputs* in)
{
    if (c.config.report.posture && OsUpdates::here() == OsUpdates::Os::Windows)
    {
        const PackageRunner* packages = around.packages ? around.packages->runner() : nullptr;

        (packages ? packages->holds() : UpdateHolds()).addFacts(&in->posture);
    }

    const std::string manager = around.software.products().manager();
    for (const auto& [name, id] : around.catalogue->systemNames(manager, c.voice.now()))
    {
        in->packages.push_back(name);
    }

    if (const PoolKeeper* pools = around.vms ? around.vms->pools() : nullptr)
    {
        in->pools = pools->state().pools;
        in->runnerDays = pools->state().runnerDays;
    }

    if (VmRunner* vms = around.vms ? around.vms->runner() : nullptr)
    {
        in->vms = vms->owned();
        in->otherVms = vms->others();
        vms->look(); // for the next report
    }
}

} // namespace updraft::agent
