#include "BundleStart.h"

#include "updraft/agent/ReportOutbox.h"

#include "updraft/agent/BundleRunner.h"
#include "updraft/agent_run/ScriptChunk.h"
#include "updraft/agent_work/VmDesk.h"
#include "updraft/agent_work/VmRunner.h"

#include <utility>

namespace updraft::agent
{

void BundleStart::start(const PartContext& c, std::unique_ptr<BundleRunner>& part, const std::unique_ptr<VmDesk>& vms)
{
    const std::string cutOff = c.db.setting("collect.running");
    BundleRunner::Host host;

    host.chunk = [&c](const std::string& id, const ScriptChunk& chunk)
    {
        c.told->output(id, chunk);
    };

    host.running = [&c](const std::string& id)
    {
        c.db.setSetting("collect.running", id);
    };

    host.room = [&c]
    {
        return c.link.outbox().room();
    };

    host.picture = [&vms](const std::string& vm, VmRunner::Picture* job)
    {
        return vms && vms->runner() ? vms->runner()->picture(vm, job) : std::string("vms-off");
    };

    host.result = [&c](const std::string& id, const std::string& outcome, const std::string& code)
    {
        c.voice.record(outcome == "applied" ? "info" : "warn", {},
                       "command " + id + " (collect): " + outcome + (code.empty() ? "" : " (" + code + ")"));
        c.told->ended(id, outcome, code);
    };

    part = std::make_unique<BundleRunner>(
        c.scheduler, BundleRunner::Options
        {
            c.config.collect,
            c.link.machine(),
            c.config.stateDir,
            &c.link.identity()
        },
        std::move(host));

    if (!cutOff.empty())
    {
        part->interrupted(cutOff);
    }

    if (!c.config.collect.enabled && !(c.config.vms.enabled && c.config.vms.pictures))
    {
        part.reset();
    }
}

} // namespace updraft::agent
