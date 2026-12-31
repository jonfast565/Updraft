#include "TaskStart.h"

#include "updraft/agent/ScriptThread.h"
#include "updraft/agent/TaskRunner.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Script.h"
#include "updraft/model/Trust.h"

#include <utility>

namespace updraft::agent
{

void TaskStart::start(const PartContext& c, std::unique_ptr<TaskRunner>& part, const TrustKeeper& trust,
                      const std::unique_ptr<ScriptThread>& scripts)
{
    TaskRunner::Host host;

    host.now = [&c]
    {
        return c.voice.now();
    };

    host.trust = [&trust]() -> const Trust&
    {
        return trust.trust();
    };

    // an owner who takes no commands any more wants no scripts from earlier ones either
    host.refusal = [&c, &scripts](const fleet::Script& s)
    {
        return c.config.report.commands ? scripts->refusal(s) : std::string("commands-off");
    };

    host.start = [&scripts](const fleet::Command& run, const fleet::ApprovedBy& by)
    {
        return scripts->start(run, by);
    };

    host.result = [&c](const std::string& id, const std::string& outcome, const std::string& code)
    {
        c.results.tell(id, outcome, code);

        c.link.flushSoon();
    };

    host.save = [&c](const std::string& state)
    {
        c.db.setSetting("scripts.tasks", state);
        c.voice.event("schedulesChanged", base::Json(base::Json::Object{}));
    };

    host.log = [&c](const std::string& level, const std::string& message)
    {
        c.voice.record(level, {}, message);
    };

    part = std::make_unique<TaskRunner>(c.scheduler, c.link.machine(), std::move(host));

    part->resume(c.db.setting("scripts.tasks"));
}

} // namespace updraft::agent
