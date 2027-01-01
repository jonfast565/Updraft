#include "WorkTable.h"

#include "../fleet/CommandResults.h"
#include "../fleet/FleetLink.h"
#include "../start/RunningParts.h"
#include "CollectWork.h"
#include "FetchWork.h"
#include "FilesWork.h"
#include "InstallJobWork.h"
#include "PackagesWork.h"
#include "QueuedFetchWork.h"
#include "QueuedInstallWork.h"
#include "QueuedPackagesWork.h"
#include "RestartWork.h"
#include "ScriptWork.h"
#include "TaskWork.h"
#include "VmWork.h"

namespace updraft::agent
{

// In the order they are asked for a command's id, and shown. Each looks for the part it is about when it is asked: some
// come and go with the settings.
std::unique_ptr<WorkControl> WorkTable::make(const Around& around)
{
    const auto tell = [around](const std::string& command, const std::string& code)
    {
        if (!around.config.report.url.empty())
        {
            around.results.tell(command, "applied", code);
            around.link.flushSoon();
        }
    };

    const auto cancelled = [around](const std::string& command)
    {
        around.results.tell(command, "failed", "cancelled");
        around.link.flushSoon();
        around.voice.changed();
    };

    auto control = std::make_unique<WorkControl>(around.voice, around.scheduler, tell);
    const RunningParts& parts = around.parts;

    control->add(std::make_unique<ScriptWork>(parts.scripts));
    control->add(std::make_unique<FetchWork>(*control, parts.fetches));
    control->add(std::make_unique<QueuedFetchWork>(*control, parts.fetches));
    control->add(std::make_unique<QueuedInstallWork>(*control, around.installs, cancelled));
    control->add(std::make_unique<InstallJobWork>(around.installs));
    control->add(std::make_unique<PackagesWork>(parts.packages));
    control->add(std::make_unique<QueuedPackagesWork>(*control, parts.packages));
    control->add(std::make_unique<VmWork>(parts.vms));
    control->add(std::make_unique<CollectWork>(parts.bundles));
    control->add(std::make_unique<FilesWork>(parts.files));
    control->add(std::make_unique<RestartWork>(parts.restarts));
    control->add(std::make_unique<TaskWork>(parts.tasks));

    return control;
}

} // namespace updraft::agent
