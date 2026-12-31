#include "RolloutsQuickWorld.h"

#include "support/AdminSession.h"

#include "../support/FleetServerTest.h"
#include "../support/QuickLook.h"
#include "support/Operators.h"
#include "support/Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/console_core/RolloutPlans.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/model/CarriedStepBack.h"
#include "updraft/model/ChannelTarget.h"
#include "updraft/model/PackagePolicy.h"
#include "updraft/model/PackageTarget.h"
#include "updraft/model/Policy.h"
#include "updraft/model/ProductPolicy.h"
#include "updraft/model/Resolution.h"
#include "updraft/model/ResolveContext.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/rollout/PlanCodec.h"
#include "updraft/secret_store/MemoryStore.h"

#include <QDir>
#include <QJsonDocument>
#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::fleet_ui;

RolloutsQuickWorld::RolloutsQuickWorld(bool knows)
{
    keys::KeyRing::use(std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));

    if (knows)
    {
        learn();
    }

    QString err;

    REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
    REQUIRE(base::Fs::writeFileAtomic(path("publisher.key"), base::Crypto::toBase64(pair.secretKey)));

    publish::PolicyEditor editor = publish::PolicyEditor::empty();

    REQUIRE(editor.promote("acme-app", "stable", "2.0.0").empty());

    const auto result = editor.finish(pair.secretKey, nullptr);

    REQUIRE((publish::PolicyFile{ result->json, result->signature }.write(path("channels.json"), nullptr)));

    for (int i = 0; i < 8; ++i)
    {
        state(i, "2.0.0");
    }

    REQUIRE(client.setSession(QUrl(base()), ::updraft::test::AdminSession::get()).isEmpty());
    plans = std::make_unique<RolloutPlans>(&client, QString::fromStdString(path("plans")));
    core.follow(plans.get());
    made = std::make_unique<FleetWindow>(&core);
    made->desk()->setRolloutPlans(plans.get());
    made->desk()->setPlace(ConsoleDesk::Rollouts);
    made->show();
    client.refresh();
    UPDRAFT_TRY_COMPARE(int(client.machines().size()), 8, 10000);
    UPDRAFT_TRY(w()->isActive(), 5000);
}

QString RolloutsQuickWorld::plan(int soak) const
{
    rollout::Plan plan = plans->fresh();
    plan.name = "acme-app 2.1.0";
    plan.version = rollout::VersionChange{ "acme-app", "2.1.0", "stable", path("channels.json") };

    plan.rings =
    {
        *rollout::PlanCodec::ringFromText("group:canary,soak=" + std::to_string(soak) + "m,min-results=1"),
        *rollout::PlanCodec::ringFromText("everyone")
    };

    REQUIRE(plans->save(plan));
    UPDRAFT_TRY(staged()->list()->count() == 1 && !staged()->approve().isEmpty(), 10000);
    return staged()->chosen();
}

void RolloutsQuickWorld::approveFirst() const
{
    REQUIRE(test::QuickLook::click(w(), "sign"));
    useKey();
    REQUIRE(test::QuickLook::click(w(), "yes"));
    UPDRAFT_TRY_COMPARE(int(plans->views().first().plan.approvedRings.size()), 1, 10000);
    UPDRAFT_TRY(!staged()->approve().isEmpty() &&
                    staged()->rings()->rows()[0].value("healthy").toString() != QString::fromUtf8("–"),
                10000);
}

void RolloutsQuickWorld::type(const QString& field, const QString& text) const
{
    QQuickItem* item = test::QuickLook::item(w(), field);

    REQUIRE_MESSAGE(item, qPrintable(field));
    item->forceActiveFocus();
    QTest::keyClick(w(), Qt::Key_A, Qt::ControlModifier);

    for (const QChar c : text)
    {
        QTest::keyClick(w(), c.toLatin1());
    }

    test::QuickLook::settle();
}

fleet::Command RolloutsQuickWorld::command(fleet::CommandAction a, const std::string& product,
                                           const std::string& version) const
{
    fleet::Command command = test::Operators::script(100, machine(0));
    command.action = a;
    command.script = {};
    command.product = product;
    command.version = version;

    command.machines.clear();
    command.allMachines = true;
    return command;
}
