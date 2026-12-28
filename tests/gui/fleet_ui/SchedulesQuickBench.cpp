#include "SchedulesQuickBench.h"

#include <QJsonDocument>
#include <QVariant>

using namespace updraft;

fleet::Command SchedulesQuickBench::timed(const std::string& name, const std::string& rule,
                                          std::vector<std::string> machines)
{
    fleet::Command command = script("sh", "echo clean\n");
    command.machines = std::move(machines);

    command.schedule.emplace();
    command.schedule->name = name;
    command.schedule->kind = fleet::TaskSchedule::Kind::Rule;
    command.schedule->until = command.issued + std::chrono::days(60);
    command.schedule->rule =
        fleet::RuleTimes::make(rule, fleet::RuleTimes::dayOf(command.issued), command.issued, command.schedule->until);
    REQUIRE_MESSAGE(command.schedule->problem(command.issued).empty(), command.schedule->problem(command.issued));
    return command;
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
