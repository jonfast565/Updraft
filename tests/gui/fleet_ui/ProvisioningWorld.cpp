#include "ProvisioningWorld.h"

#include "support/AdminSession.h"

#include "../support/FleetServerTest.h"
#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "support/Fetch.h"
#include "support/Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet_forms/VmListForm.h"
#include "updraft/fleet_ui/SendDesk.h"
#include "updraft/secret_store/MemoryStore.h"

#include <QFile>
#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::fleet_ui;

ProvisioningWorld::ProvisioningWorld()
{
    keys::KeyRing::use(std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));

    QString err;

    REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
    report(
        kHost, "Lab host",
        R"({"vms.count":2,"vm.lab01":"started","vm.lab02":"stopped","vmsnaps.lab01":"1","vmsnaps.lab02":"unsupported","vms.networks":"lab","vms.on.fusion":"lab01 lab02","vms.others.fusion":"Windows 11/Z","vms.others.fusion.2":"last one","vmsnap.lab01.clean":"2026-12-01T10:00:00Z 100 without"})");
    report(kOther, "Lobby", "{}");
    REQUIRE(client.setSession(QUrl(base()), ::updraft::test::AdminSession::get()).isEmpty());
    refresh(2);
}

VmListForm* ProvisioningWorld::vms()
{
    desk.begin({ fleet::CommandAction::Vm, {}, {}, std::nullopt, {} });

    auto* form = desk.formOf<VmListForm>();

    form->set("op", "start");
    UPDRAFT_TRY(!form->offers().value("name").toStringList().isEmpty(),
                10000); // what the machines report comes a moment later
    form->set("op", "create");
    return form;
}

fleet::Command ProvisioningWorld::sent()
{
    desk.target()->choose({ false, {}, { kHost.toStdString() } });
    desk.goTo(SendDesk::Review);
    UPDRAFT_COMPARE(desk.step(), int(SendDesk::Review));
    desk.key()->use(file("alex.key", QByteArray::fromStdString(base::Crypto::toBase64(alex.who.pair.secretKey))));
    UPDRAFT_COMPARE(desk.whyNot(), QString());
    desk.next();
    UPDRAFT_COMPARE(desk.problem(), QString());

    base::Json reply;
    const std::string poll = R"({"reports":[],"machine":")" + kHost.toStdString() + R"(","after":{}})";

    const auto arrived = [&]
    {
        reply = *base::Json::parse(test::Fetch::run("POST", base().toStdString() + "/v1/report", "", poll).body);
        return reply["commands"].isArray() && !reply["commands"].array().empty();
    };

    UPDRAFT_TRY(arrived(), 10000);

    const base::Json& envelope = reply["commands"].array().back();
    const auto verified =
        fleet::CommandVerifier::verify(envelope.isString() ? envelope.asString() : envelope.dump(), alex.fleet.trust(),
                                       { kHost.toStdString(), {}, base::Time::now(), {} });

    REQUIRE(verified.command);
    return *verified.command;
}
