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

    base::Json o = base::Json()
                       .set("id", t.id)
                       .set("accounts", std::move(accounts))
                       .set("cosign", t.needsTwo)
                       .set("issued", base::Time::toIso(t.issued))
                       .set("paused", t.paused);
    o.set("script", Script::toJson(t.script)).set("schedule", TaskSchedule::toJson(t.schedule));

    if (t.last)
    {
        o.set("last", base::Time::toIso(*t.last, true));
    }

    return o;
}

std::optional<ScheduledTask> TaskJson::read(const base::Json& o)
{
    ScheduledTask t;
    t.id = o["id"].asString();
    t.needsTwo = o["cosign"].asBool(false);
    t.paused = o["paused"].asBool(false);
    const auto issued = base::Time::parseIso(o["issued"].asString());

    if (!issued || !CommandCodec::validId(t.id) || t.id.size() > TaskRun::kMaxTaskId || o["accounts"].size() == 0)
    {
        return std::nullopt;
    }

    t.issued = *issued;

    for (const base::Json& a : o["accounts"].array())
    {
        if (!Account::validId(a.asString()))
        {
            return std::nullopt;
        }

        t.accounts.push_back(a.asString());
    }

    if (o.contains("last") && !(t.last = base::Time::parseIso(o["last"].asString())))
    {
        return std::nullopt;
    }

    std::string why;
    if (!Script::read(o["script"], &t.script, &why) || !TaskSchedule::read(o["schedule"], t.issued, &t.schedule, &why))
    {
        return std::nullopt;
    }

    return t;
}

} // namespace updraft::fleet
