#include "HeldPackages.h"

#include "updraft/agent/CentralSettings.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_work/PackageRunner.h"
#include "updraft/base/Fs.h"
#include "updraft/os_packages/PackageHolds.h"

#include <iostream>

using namespace updraft;
using namespace updraft::agent;

bool HeldPackages::openState(const std::string& configPath, StateDb* db, std::string* manager)
{
    std::string why;
    const auto log = [](const std::string&, const std::string&) {};
    const auto cfg = CentralSettings::load(configPath, &why, log, false);
    const std::string file = cfg ? cfg->stateDir + "/updraft.db" : std::string();

    *manager = cfg ? cfg->osPackages.manager : std::string();

    return !file.empty() && base::Fs::existsAny(file) && db->open(file);
}

// Without the agent nobody would lift its holds, and those packages would get no updates ever again. Not while the
// agent's own .deb is being removed: dpkg is busy then, and the package's script lifts them as soon as it isn't.
void HeldPackages::letGo(const std::string& configPath)
{
    StateDb db;
    std::string manager;
    if (openState(configPath, &db, &manager))
    {
        os_packages::PackageHolds::liftAll(PackageRunner::readPins(db.setting(PackageRunner::kPins)), manager);
        db.setSetting(PackageRunner::kPins, {});
    }
}

int HeldPackages::print(const std::string& configPath)
{
    StateDb db;

    std::string manager;
    if (!openState(configPath, &db, &manager))
    {
        return 0;
    }

    for (const std::string& name : PackageRunner::readPins(db.setting(PackageRunner::kPins)))
    {
        std::cout << name << "\n";
    }

    return 0;
}
