#include "ConsoleCoreWorld.h"

#include "support/AdminSession.h"

#include "../../../libs/fleet_server/src/FleetServer.h"
#include "../support/FleetServerTest.h"
#include "../support/QtTestUtil.h"
#include "updraft/base/Fs.h"
#include "updraft/console_core/CommandSender.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/MachineOrders.h"

#include <QDir>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::fleet_ui;

ConsoleCoreWorld::ConsoleCoreWorld(const test::TestFleet* fleet)
{
    FleetServer::Options options;
    options.http.port = 0;
    options.dataFile = file();
    options.rootFile =
        dir.filePath("root.pem").toStdString(); // asked to check nothing before a test gives it a trust file
    options.updates.folder = dir.filePath("updates").toStdString();
    options.retention.auditDays = 365;

    QDir().mkpath(dir.filePath("updates"));

    const test::TestFleet own;

    REQUIRE(base::Fs::writeFileAtomic(options.rootFile, (fleet ? *fleet : own).root.front().pem()));

    if (fleet)
    {
        publish(*fleet);
    }

    server = std::make_unique<FleetServer>(options);

    QString err;

    REQUIRE_MESSAGE(FleetServerTest::start(*server, &err), qPrintable(err));
    machine(kId, "Lab host", R"({"vm.lab01":"suspended","vm.lab02":"started"})");

    const auto onNotice = [this](const QString& text)
    {
        said << text;
    };

    QObject::connect(&core, &ConsoleCore::notice, &core, onNotice);

    const auto onNotificationRaised = [this](const notify::Notification& n)
    {
        told << n;
    };

    QObject::connect(&core, &ConsoleCore::notificationRaised, &core, onNotificationRaised);

    const auto ask = [this](const ApprovalQuestion& q, ApprovalQuestion::Answer yes)
    {
        asked << q.summary;
        warned = q.warning;

        if (!answer.none())
        {
            yes({ answer, {} });
        }
    };

    core.sender()->setAskToApprove(ask);
    REQUIRE(client.setSession(QUrl(QString::fromStdString(base())), ::updraft::test::AdminSession::get()).isEmpty());
    refresh(1);
}

void ConsoleCoreWorld::vm(VmOp op, const QString& name, const QString& snapshot)
{
    fleet::VmEntry entry;
    entry.op = op;
    entry.name = name.toStdString();
    entry.snapshot = snapshot.toStdString();

    core.sender()->requestControl(MachineOrders::vmCommand(op, { name }, kId, next(), snapshot),
                                  MachineOrders::vmSummary(entry, "Lab host"),
                                  QString::fromStdString(fleet::Vms::warning(entry)));
}
