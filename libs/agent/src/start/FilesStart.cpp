#include "FilesStart.h"

#include "updraft/base/AppPaths.h"
#include "updraft/fleet/Rights.h"

#include <utility>

namespace updraft::agent
{

void FilesStart::start(const PartContext& c, std::unique_ptr<MachineFiles>& part, TrustKeeper& trust)
{
    if (!c.config.files.enabled)
    {
        return;
    }

    MachineFiles::Host host;

    host.record = [&c](const std::string& level, const std::string& text)
    {
        c.voice.record(level, {}, text);
    };

    host.changed = [&c]
    {
        c.voice.event("workChanged");
    };

    host.allowed = [&trust](const files::Operation& op)
    {
        return allowed(trust.trust(), op);
    };

    part = std::make_unique<MachineFiles>(
        c.scheduler, MachineFiles::Options
        {
            c.config.files,
            c.config.stateDir + "/files.json",
            own(c.config)
        },
        std::move(host));
}

std::vector<std::string> FilesStart::own(const AgentConfig& c)
{
    std::vector<std::string> all
    {
        c.stateDir, base::AppPaths::stateDir(Scope::System), base::AppPaths::stateDir(Scope::User)
    };

    if (!c.file.empty())
    {
        all.push_back(c.file);
    }

    return all;
}

bool FilesStart::allowed(const Trust& trust, const files::Operation& op)
{
    const Account* account = trust.file() ? trust.file()->find(op.account) : nullptr;

    return account && fleet::Rights::may(*account, fleet::CommandAction::Files);
}

} // namespace updraft::agent
