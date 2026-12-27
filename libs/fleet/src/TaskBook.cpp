#include "updraft/fleet/TaskBook.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;
using base::TimePoint;

namespace
{

class TaskJson
{
public:
    static Json write(const ScheduledTask& t)
    {
        Json accounts = Json::Array{};

        for (const std::string& a : t.accounts)
        {
            accounts.push(a);
        }

        Json o = Json()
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

    static std::optional<ScheduledTask> read(const Json& o)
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

        for (const Json& a : o["accounts"].array())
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
        if (!Script::read(o["script"], &t.script, &why) ||
            !TaskSchedule::read(o["schedule"], t.issued, &t.schedule, &why))
        {
            return std::nullopt;
        }

        return t;
    }
};

} // namespace

std::optional<TimePoint> ScheduledTask::due(TimePoint now) const
{
    const auto slot = paused ? std::nullopt : schedule.slot(now, issued);
    return slot && (!last || *slot > *last) ? slot : std::nullopt;
}

bool ScheduledTask::over(TimePoint now) const
{
    const auto slot = schedule.slot(now, issued);
    return !(slot && (!last || *slot > *last)) && !schedule.next(now, issued);
}

bool TaskBook::restore(std::string_view text)
{
    m_tasks.clear();

    if (text.empty())
    {
        return true;
    }

    const auto o = Json::parse(text);

    if (!o || (*o)["format"].integer() != 1 || !(*o)["tasks"].isArray() || (*o)["tasks"].size() > kMost)
    {
        return false;
    }

    std::vector<ScheduledTask> tasks;

    for (const Json& one : (*o)["tasks"].array())
    {
        auto t = TaskJson::read(one);

        if (!t)
        {
            return false;
        }

        tasks.push_back(std::move(*t));
    }

    m_tasks = std::move(tasks);
    return true;
}

std::string TaskBook::dump() const
{
    if (m_tasks.empty())
    {
        return {};
    }

    Json tasks = Json::Array{};

    for (const ScheduledTask& t : m_tasks)
    {
        tasks.push(TaskJson::write(t));
    }

    return Json().set("format", 1).set("tasks", std::move(tasks)).dump();
}

std::string TaskBook::add(const Command& opened, const ApprovedBy& by)
{
    if (!opened.schedule || by.approvers.empty())
    {
        return "no-schedule";
    }

    remove(opened.id);

    if (m_tasks.size() >= kMost)
    {
        return "too-many";
    }

    ScheduledTask t
    {
        opened.id,
        {},
        opened.needsTwo,
        opened.script,
        *opened.schedule,
        opened.issued,
        {},
        false
    };

    for (const Approver& s : by.approvers)
    {
        t.accounts.push_back(s.account);
    }

    m_tasks.push_back(std::move(t));
    return {};
}

bool TaskBook::remove(std::string_view id)
{
    return std::erase_if(m_tasks,
                         [id](const ScheduledTask& t)
                         {
                             return t.id == id;
                         }) > 0;
}

const ScheduledTask* TaskBook::find(std::string_view id) const
{
    const auto it = std::find_if(m_tasks.begin(), m_tasks.end(),
                                 [id](const ScheduledTask& t)
                                 {
                                     return t.id == id;
                                 });
    return it == m_tasks.end() ? nullptr : &*it;
}

bool TaskBook::setPaused(std::string_view id, bool paused)
{
    auto* t = const_cast<ScheduledTask*>(find(id));

    if (!t || t->paused == paused)
    {
        return false;
    }

    t->paused = paused;
    return true;
}

const ScheduledTask* TaskBook::due(TimePoint now) const
{
    const ScheduledTask* first = nullptr;

    std::optional<TimePoint> since;
    for (const ScheduledTask& t : m_tasks)
    {
        const auto slot = t.due(now);

        if (!slot || (since && *since <= *slot))
        {
            continue;
        }

        first = &t;
        since = slot;
    }

    return first;
}

std::string TaskBook::begin(std::string_view id, TimePoint slot)
{
    auto* t = const_cast<ScheduledTask*>(find(id));

    if (!t)
    {
        return {};
    }

    t->last = slot;
    return TaskRun::id(id, slot);
}

std::vector<ScheduledTask> TaskBook::takeOver(TimePoint now)
{
    std::vector<ScheduledTask> ended;

    for (const ScheduledTask& t : m_tasks)
    {
        if (t.over(now))
        {
            ended.push_back(t);
        }
    }

    std::erase_if(m_tasks,
                  [now](const ScheduledTask& t)
                  {
                      return t.over(now);
                  });
    return ended;
}

std::optional<TimePoint> TaskBook::next(TimePoint now) const
{
    std::optional<TimePoint> first;

    for (const ScheduledTask& t : m_tasks)
    {
        const auto at = t.schedule.next(now, t.issued);
        if (at && (!first || *at < *first))
        {
            first = at;
        }
    }

    return first;
}

std::vector<TaskBook::Coming> TaskBook::coming(TimePoint now) const
{
    std::vector<Coming> out;

    for (const ScheduledTask& t : m_tasks)
    {
        const auto at = t.paused ? std::nullopt : t.schedule.next(now, t.issued);
        if (at || t.paused)
        {
            out.push_back({ t.id, t.schedule.name, at });
        }
    }

    std::stable_sort(out.begin(), out.end(),
                     [](const Coming& a, const Coming& b)
                     {
                         return a.next.value_or(TimePoint::max()) < b.next.value_or(TimePoint::max());
                     });
    return out;
}

TaskBook::Standing TaskBook::standing(const ScheduledTask& task, const Trust& trust, std::string_view machine,
                                      TimePoint now, ApprovedBy* by)
{
    by->approvers.clear();

    if (!trust.file())
    {
        return Standing::Wait;
    }

    for (const std::string& id : task.accounts)
    {
        const Account* a = trust.file()->find(id);

        if (!a || a->kind == Account::Kind::Automation || !Rights::may(*a, CommandAction::RunScript) ||
            !a->covers(machine))
        {
            return Standing::Ended;
        }

        const auto c = std::find_if(a->certificates.rbegin(), a->certificates.rend(),
                                    [now](const AccountCertificate& one)
                                    {
                                        return one.valid(now);
                                    });
        if (c != a->certificates.rend())
        {
            by->approvers.push_back({ a->id, a->label, c->fingerprint(), c->key });
        }
    }

    if (task.accounts.size() < 2 && (task.needsTwo || Rights::needsTwo(trust, CommandAction::RunScript)))
    {
        return Standing::Ended;
    }

    return by->approvers.size() == task.accounts.size() ? Standing::Good : Standing::Wait;
}

} // namespace updraft::fleet
