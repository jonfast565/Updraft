// +--------------------------------------------------------------------------------------------------+
// | File:        RolloutPlansConsole.h                                                               |
// | Description: A connected console with the world's plans, and nobody at a window.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RolloutPlansWorld.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/RolloutPlans.h"
#include "updraft/fleet_ui/StagedDesk.h"

#include <QSettings>

#include <cstdlib>

using namespace updraft;
using namespace updraft::fleet_ui;

// A connected console with the world's plans, and nobody at a window.
struct RolloutPlansConsole
{
    QtFleetClient client;
    ConsoleCore core{ &client };
    Publishing publishing;
    RolloutPlans plans;
    StagedDesk desk{ &core };
    QStringList said;
    QList<notify::Notification> notices;

    explicit RolloutPlansConsole(RolloutPlansWorld& world);

    QString cell(int row, const char* what) { return desk.rings()->rows()[row].value(what).toString(); }

    QString status() const { return desk.phase() + ' ' + desk.reason() + ' ' + desk.notes().join(' '); }

    const rollout::Plan& plan() const { return plans.view(desk.chosen())->plan; }

    bool heard(const char* part) const
    {
        const auto matches = [&](const QString& t)
        {
            return t.contains(part);
        };

        return std::ranges::any_of(said, matches);
    }

    bool judged() const
    {
        const RolloutView* view = plans.view(desk.chosen());

        return view && view->seen;
    }

    // 2.1.0 to these rings, saved.
    rollout::Plan version(const RolloutPlansWorld& world, const std::vector<std::string>& rings);

    // Sign as the sheet would, with what the page shows now.
    void approve(const QString& key, const QString& reason = {});

    void publishAgain()
    {
        said.clear();
        plans.publishAgain(desk.chosen());
    }
};
