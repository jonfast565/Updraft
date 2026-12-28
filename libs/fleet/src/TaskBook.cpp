#include "updraft/fleet/TaskBook.h"

#include "TaskJson.h"
#include "updraft/fleet/Rights.h"
#include "updraft/fleet/ScheduledTask.h"
#include "updraft/fleet/TaskRun.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;
using base::TimePoint;

bool TaskBook::restore(std::string_view text)
{
    m_tasks.clear();

    if (text.empty())
    {
        return true;
    }

    const auto parsed = Json::parse(text);

    if (!parsed || (*parsed)["format"].integer() != 1 || !(*parsed)["tasks"].isArray() ||
        (*parsed)["tasks"].size() > kMost)
    {
        return false;
    }

    std::vector<ScheduledTask> tasks;

    for (const Json& one : (*parsed)["tasks"].array())
    {
        auto json = TaskJson::read(one);

        if (!json)
        {
            return false;
        }

        tasks.push_back(std::move(*json));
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

    ScheduledTask task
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
        task.accounts.push_back(s.account);
    }

    m_tasks.push_back(std::move(task));
    return {};
}

bool TaskBook::remove(std::string_view id)
{
    auto hasId = [id](const ScheduledTask& t)
    {
        return t.id == id;
    };

    return std::erase_if(m_tasks, std::move(hasId)) > 0;
}

const ScheduledTask* TaskBook::find(std::string_view id) const
{
    auto hasId = [id](const ScheduledTask& t)
    {
        return t.id == id;
    };

    const auto it = std::find_if(m_tasks.begin(), m_tasks.end(), std::move(hasId));

    return it == m_tasks.end() ? nullptr : &*it;
}

bool TaskBook::setPaused(std::string_view id, bool paused)
{
    auto* result = const_cast<ScheduledTask*>(find(id));

    if (!result || result->paused == paused)
    {
        return false;
    }

    result->paused = paused;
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
    auto* result = const_cast<ScheduledTask*>(find(id));

    if (!result)
    {
        return {};
    }

    result->last = slot;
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

    auto matches = [now](const ScheduledTask& t)
    {
        return t.over(now);
    };

    std::erase_if(m_tasks, std::move(matches));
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

    const auto isBefore = [](const Coming& a, const Coming& b)
    {
        return a.next.value_or(TimePoint::max()) < b.next.value_or(TimePoint::max());
    };

    std::stable_sort(out.begin(), out.end(), isBefore);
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
        const Account* account = trust.file()->find(id);

        if (!account || account->kind == Account::Kind::Automation ||
            !Rights::may(*account, CommandAction::RunScript) || !account->covers(machine))
        {
            return Standing::Ended;
        }

        auto matches = [now](const AccountCertificate& one)
        {
            return one.valid(now);
        };

        const auto found =
            std::find_if(account->certificates.rbegin(), account->certificates.rend(), std::move(matches));
        if (found != account->certificates.rend())
        {
            by->approvers.push_back({ account->id, account->label, found->fingerprint(), found->key });
        }
    }

    if (task.accounts.size() < 2 && (task.needsTwo || Rights::needsTwo(trust, CommandAction::RunScript)))
    {
        return Standing::Ended;
    }

    return by->approvers.size() == task.accounts.size() ? Standing::Good : Standing::Wait;
}

} // namespace updraft::fleet
