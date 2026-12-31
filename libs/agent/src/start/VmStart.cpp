#include "VmStart.h"

#include "updraft/agent/MachineReports.h"
#include "updraft/agent_work/VmDesk.h"

#include <utility>

namespace updraft::agent
{

void VmStart::start(const PartContext& c, std::unique_ptr<VmDesk>& part, const std::unique_ptr<MachineReports>& reports)
{
    VmDesk::Host host;

    host.changed = [&c, &reports]
    {
        c.db.setSetting("telemetry.report.ts", {}); // telemetry goes with the next report
        reports->telemetry();
    };

    host.record = [&c](const std::string& level, const std::string& text)
    {
        c.voice.record(level, {}, text);
    };

    part = std::make_unique<VmDesk>(c.config, c.db, c.scheduler, *c.told, std::move(host));

    part->begin();
}

} // namespace updraft::agent
