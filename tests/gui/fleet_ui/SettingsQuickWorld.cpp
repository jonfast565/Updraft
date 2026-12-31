#include "SettingsQuickWorld.h"

#include "../../../libs/fleet_server/src/FleetServer.h"
#include "../support/FleetServerTest.h"
#include "../support/QuickLook.h"
#include "support/AdminSession.h"
#include "support/Test.h"
#include "updraft/console_core/FleetEvents.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRef.h"

#include <QDir>
#include <QMetaProperty>
#include <QSettings>
#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::fleet_ui;

SettingsQuickWorld::SettingsQuickWorld()
{
    core.session()->setStore(&sessions);

    const auto open = [](const QUrl&)
    {
        return false;
    };

    core.session()->setBrowser(open);
    publishing.setCopies(dir.filePath("copies"));
    publishing.setSettings(&settings);
    core.follow(&publishing);

    for (const auto& c : FleetEvents::categories())
    {
        notifier.addCategory(c);
    }

    made = std::make_unique<FleetWindow>(&core);
    made->desk()->setPublishing(&publishing);
    desk()->setNotifier(&notifier);
    desk()->setSettings(&settings);
    made->desk()->setPlace(ConsoleDesk::Settings);
    made->show();
    UPDRAFT_TRY(w()->isActive(), 5000);
}

void SettingsQuickWorld::connect(accounts::Role role)
{
    FleetServer::Options options;
    options.rootFile = root("server-root.pem", fleet).toStdString();
    options.updates.folder = path("updates");

    REQUIRE(QDir().mkpath(dir.filePath("updates")));
    publish(fleet);
    server = std::make_unique<FleetServer>(options);

    QString err;

    REQUIRE_MESSAGE(FleetServerTest::start(*server, &err), qPrintable(err));

    const auto takeRole = [&]
    {
        auto admin = server->accounts().store().byName(test::TestAdmin::kName).value();
        admin.role = role;

        REQUIRE(server->accounts().store().save(admin));
    };

    server->exclusively(takeRole);

    fleet_client::Session session = test::AdminSession::get();
    session.role = accounts::Roles::name(role);

    core.session()->signedIn(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server->port())), session);
    UPDRAFT_TRY(client.connected(), 10000);
}

void SettingsQuickWorld::type(const QString& field, const QString& text) const
{
    QQuickItem* item = test::QuickLook::item(w(), field);

    REQUIRE_MESSAGE(item, qPrintable(field));
    item->forceActiveFocus();
    QTest::keyClick(w(), Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(w(), Qt::Key_Delete);

    for (const QChar c : text)
    {
        QTest::keyClick(w(), c.toLatin1());
    }

    test::QuickLook::settle();
}

void SettingsQuickWorld::tabTo(const QString& name) const
{
    for (int i = 0; i < 40 && focused() != name; ++i)
    {
        QTest::keyClick(w(), Qt::Key_Tab);
        test::QuickLook::settle();
    }

    UPDRAFT_COMPARE(focused(), name);
}
