// +--------------------------------------------------------------------------------------------------+
// | File:        SchedulesQuickBench.h                                                               |
// | Description: The console's page of schedules, with scheduled scripts and the results machines    |
// |              report for them.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScriptWorld.h"
#include "support/TestAdmin.h"
#include "updraft/fleet_ui/SchedulesDesk.h"

#include <QJsonDocument>

using namespace updraft;
using namespace updraft::fleet_ui;

struct SchedulesQuickBench : test::ScriptWorld
{
    using Op = fleet::JobControl::Op;

    SchedulesDesk* d = nullptr;

    SchedulesQuickBench()
        : d(desk()->rollouts()->schedules())
    {
        desk()->setPlace(ConsoleDesk::Rollouts);
        desk()->rollouts()->setView(RolloutsDesk::Schedules);
    }

    fleet::Command timed(const std::string& name, const std::string& rule = "every weekday at 09:00 and 17:00",
                         std::vector<std::string> machines = { kMac, kPc });

    void says(const std::string& id, const char* machine, const char* outcome, const char* code) const
    {
        report(entry("command_result", id, machine).set("outcome", outcome).set("code", code).set("final", true));
    }

    QVariantMap act(Op op) const;

    QString act(Op op, const char* what) const { return act(op)[what].toString(); }

    QString line(int row) const { return d->list()->rows().value(row).value("line").toString(); }

    QString fact(const char* key) const
    {
        const int row = d->facts()->rowOf(QLatin1String(key));

        return row < 0 ? QString() : d->facts()->rows()[row].value("value").toString();
    }

    static QString button(Op op) { return "scheduleAct" + QString::number(int(op)); }

    // The command that was sent last, as the server keeps it.
    base::Json newest() const
    {
        return (*base::Json::parse(
            test::Fetch::run("GET", base().toStdString() + "/admin/commands", ::updraft::test::TestAdmin::kToken, "")
                .body))["commands"][0];
    }
};
