#include "TaskScheduleReader.h"

#include "updraft/fleet/TaskSchedule.h"

#include <algorithm>
#include <cstdio>

namespace updraft::fleet
{

bool TaskScheduleReader::known(const base::Json& o, TaskSchedule::Kind kind, std::string* why)
{
    using K = TaskSchedule::Kind;

    for (const auto& [key, v] : o.object())
    {
        const bool ok = key == "name" || key == "kind" || (key == "until" && kind != K::Once) ||
                        (key == "minutes" && kind == K::Every) || (key == "days" && kind == K::Daily) ||
                        (key == "window_minutes" && kind != K::Every) ||
                        (key == "at" && (kind == K::Daily || kind == K::Once)) ||
                        ((key == "rule" || key == "from") && kind == K::Rule);
        if (!ok)
        {
            return refuse(why, "schedule: " + key + " does not belong there");
        }
    }

    return true;
}

bool TaskScheduleReader::days(const base::Json& v, std::set<int>* out)
{
    if (v.isNull())
    {
        return true;
    }

    if (!v.isArray() || v.size() == 0)
    {
        return false;
    }

    for (const base::Json& d : v.array())
    {
        const auto it = std::find(kDays.begin(), kDays.end(), d.asString());
        if (it == kDays.end() || !out->insert(int(it - kDays.begin()) + 1).second)
        {
            return false;
        }
    }

    return true;
}

bool TaskScheduleReader::number(const base::Json& v, int* out)
{
    const auto number = v.integer();

    if (!number || *number < 0 || *number > 1000000)
    {
        return false;
    }

    *out = int(*number);

    return true;
}

} // namespace updraft::fleet
