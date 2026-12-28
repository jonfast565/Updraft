#include "TaskJson.h"

#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/ScheduledTask.h"
#include "updraft/fleet/TaskRun.h"
#include "updraft/model/Account.h"

namespace updraft::fleet
{

base::Json TaskJson::write(const ScheduledTask& t)
{
    base::Json accounts = base::Json::Array{};

    for (const std::string& a : t.accounts)
    {
        accounts.push(a);
    }

    base::Json json = base::Json()
                          .set("id", t.id)
                          .set("accounts", std::move(accounts))
                          .set("cosign", t.needsTwo)
                          .set("issued", base::Time::toIso(t.issued))
                          .set("paused", t.paused);

    json.set("script", Script::toJson(t.script)).set("schedule", TaskSchedule::toJson(t.schedule));

    if (t.last)
    {
        json.set("last", base::Time::toIso(*t.last, true));
    }

    return json;
}

std::optional<ScheduledTask> TaskJson::read(const base::Json& o)
{
    ScheduledTask task;
    task.id = o["id"].asString();
    task.needsTwo = o["cosign"].asBool(false);
    task.paused = o["paused"].asBool(false);
    const auto issued = base::Time::parseIso(o["issued"].asString());

    if (!issued || !CommandCodec::validId(task.id) || task.id.size() > TaskRun::kMaxTaskId || o["accounts"].size() == 0)
    {
        return std::nullopt;
    }

    task.issued = *issued;

    for (const base::Json& a : o["accounts"].array())
    {
        if (!Account::validId(a.asString()))
        {
            return std::nullopt;
        }

        task.accounts.push_back(a.asString());
    }

    if (o.contains("last") && !(task.last = base::Time::parseIso(o["last"].asString())))
    {
        return std::nullopt;
    }

    std::string why;
    if (!Script::read(o["script"], &task.script, &why) ||
        !TaskSchedule::read(o["schedule"], task.issued, &task.schedule, &why))
    {
        return std::nullopt;
    }

    return task;
}

} // namespace updraft::fleet
