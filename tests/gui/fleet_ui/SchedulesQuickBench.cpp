#include "SchedulesQuickBench.h"

#include <QJsonDocument>
#include <QVariant>

using namespace updraft;

fleet::Command SchedulesQuickBench::timed(const std::string& name, const std::string& rule,
                                          std::vector<std::string> machines)
{
    fleet::Command c = script("sh", "echo clean\n");
    c.machines = std::move(machines);
    c.schedule.emplace();
    c.schedule->name = name;
    c.schedule->kind = fleet::TaskSchedule::Kind::Rule;
    c.schedule->until = c.issued + std::chrono::days(60);
    c.schedule->rule = fleet::RuleTimes::make(rule, fleet::RuleTimes::dayOf(c.issued), c.issued, c.schedule->until);
    REQUIRE_MESSAGE(c.schedule->problem(c.issued).empty(), c.schedule->problem(c.issued));
    return c;
}

QVariantMap SchedulesQuickBench::act(Op op) const
{
    for (const QVariant& a : d->acts())
    {
        if (a.toMap()["op"].toInt() == int(op))
        {
            return a.toMap();
        }
    }

    return {};
}
