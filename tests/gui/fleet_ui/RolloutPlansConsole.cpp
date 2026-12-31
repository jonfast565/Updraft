#include "RolloutPlansConsole.h"

#include "support/AdminSession.h"

#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "RolloutPlansWorld.h"
#include "support/Test.h"
#include "updraft/console_core/RolloutPlans.h"
#include "updraft/publish/RingApproval.h"
#include "updraft/rollout/PlanCodec.h"

#include <QSettings>

using namespace updraft;
using namespace updraft::fleet_ui;

RolloutPlansConsole::RolloutPlansConsole(RolloutPlansWorld& world)
    : plans(&client, world.plans())
{
    const auto onNotificationRaised = [this](const notify::Notification& n)
    {
        notices << n;
    };

    QObject::connect(&plans, &RolloutPlans::notificationRaised, &plans, onNotificationRaised);

    const auto onNotice = [this](const QString& t)
    {
        said << t;
    };

    QObject::connect(&plans, &RolloutPlans::notice, &plans, onNotice);
    plans.setPublishing(&publishing);
    core.follow(&publishing);
    core.follow(&plans);
    desk.setPlans(&plans);
    REQUIRE(client.setSession(world.url(), ::updraft::test::AdminSession::get()).isEmpty());
    client.refresh();
    UPDRAFT_TRY(client.connected() && !client.machines().isEmpty(), 10000);
}

rollout::Plan RolloutPlansConsole::version(const RolloutPlansWorld& world, const std::vector<std::string>& rings)
{
    rollout::Plan plan = plans.fresh();
    plan.name = "acme-app 2.1.0 (stable)";
    plan.version = rollout::VersionChange{ "acme-app", "2.1.0", "stable", world.policyFile() };

    plan.rings.clear();

    for (const std::string& r : rings)
    {
        plan.rings.push_back(*rollout::PlanCodec::ringFromText(r));
    }

    REQUIRE(plans.save(plan));
    UPDRAFT_TRY(judged() && status().contains("Not started"), 10000);
    return plan;
}

void RolloutPlansConsole::approve(const QString& key, const QString& reason)
{
    UPDRAFT_TRY(judged(), 10000);
    said.clear();

    const RolloutView& view = *plans.view(desk.chosen());
    const auto verdict = *view.verdict();
    const auto machines =
        publish::RingApproval::propose(view.plan, *view.seen, plans.inventory(), std::nullopt).machines;

    plans.approveRing(desk.chosen(),
    {
        keys::KeyRef::file(key.toStdString()), reason, verdict.phaseName(), verdict.failures(), machines
    });
}
