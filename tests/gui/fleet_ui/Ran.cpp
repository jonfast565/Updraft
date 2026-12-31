#include "Ran.h"

#include "updraft/agent_config/AgentConfig.h"
#include "updraft/console_core/CommandSender.h"
#include "updraft/fleet_forms/PrivateScripts.h"

#include "../../agent/AgentFixture.h"
#include "../../agent/TestEngine.h"
#include "../support/GuiTestNetwork.h"
#include "Refresher.h"
#include "ScriptWorld.h"

using namespace updraft;
using namespace updraft::fleet_ui;

Ran::Ran()
{
    std::string why;

    f.publisher = w.me.who;
    f.fleet = w.me.fleet;
    REQUIRE(f.init());
    f.publish("1.0.0", f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
    f.setPolicy(1, "1.0.0");

    const bool windows = base::Platform::osName(base::Platform::currentOs()) == "windows";
    AgentConfig cfg = f.config();
    cfg.report.url = w.base().toStdString() + "/v1/report";
    cfg.report.telemetry = true;
    cfg.report.commands = true;
    cfg.scripts.enabled = true;

    test::TestMachines::letIn(w.server, cfg.stateDir);
    cfg.scripts.interpreters = { windows ? "cmd" : "sh" };
    agent = std::make_unique<TestEngine>(cfg);
    REQUIRE_MESSAGE(agent->start(&why), why);
    REQUIRE(runUntilIdle(*agent));

    const auto onTimeout = [this]
    {
        agent->checkNow();
    };

    QObject::connect(&asks, &QTimer::timeout, &asks, onTimeout);
    asks.start(250);
    UPDRAFT_TRY((test::Refresher::again(w.client),
                 [&]
                 {
                     for (const QJsonValue& m : w.client.machines())
                     {
                         if (m["id"].toString() != test::ScriptWorld::kMac &&
                             m["id"].toString() != test::ScriptWorld::kPc)
                         {
                             me = m["id"].toString();
                         }
                     }

                     return !me.isEmpty();
                 }()),
                20000);
    test::Vouching::by(w.me.fleet, w.me.who, w.server, me.toStdString());
    w.core.privateScripts()->refresh();
    UPDRAFT_TRY(w.core.privateScripts()->offer({ false, {}, { me.toStdString() } }, false).problem.isEmpty(), 20000);
    REQUIRE(base::Fs::writeFileAtomic(w.path("signing.key"), base::Crypto::toBase64(f.keys.secretKey)));
    REQUIRE(base::Fs::writeFileAtomic(w.path("other.key"), base::Crypto::toBase64(w.stranger.secretKey)));
    REQUIRE(base::Fs::writeFileAtomic(w.path("no.key"), std::string("not a key\n")));

    const fleet::Command script =
        w.script(cfg.scripts.interpreters.front(), "echo " + kSecret.toStdString() + "\n", me.toStdString());
    bool sent = false;

    const auto done = [&sent](bool ok, const QString& why)
    {
        REQUIRE_MESSAGE(ok, qPrintable(why));
        sent = true;
    };

    w.core.sender()->sendCommand(script, keys::KeyRef::file(w.path("signing.key")), done, { true, {} });
    UPDRAFT_TRY(sent, 10000);
    command = QString::fromStdString(script.id);
    w.desk()->setPlace(ConsoleDesk::Scripts);

    ScriptsDesk* desk = w.desk()->scripts();

    UPDRAFT_TRY(desk->feed()->over() && desk->feed()->text().contains(kSecret), 60000);
    REQUIRE(!FleetServerTest::bodies(w.server).contains(kSecret.toUtf8())); // the server never saw it
}
