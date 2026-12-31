#include "FleetWindowWorld.h"

#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/FleetWindow.h"

#include <QApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>

using namespace updraft;
using namespace updraft::fleet_ui;

FleetWindowWorld::FleetWindowWorld(bool machines)
{
    s.start();
    s.add("alice", accounts::Role::Admin);
    s.add("oscar", accounts::Role::Operator);
    s.add("vera", accounts::Role::Viewer);

    if (machines)
    {
        reportAll();
    }

    core.session()->setStore(&store);

    const auto open = [](const QUrl&)
    {
        return false;
    };

    core.session()->setBrowser(open);
    made = std::make_unique<FleetWindow>(&core);
    made->show();
    UPDRAFT_TRY(w()->isActive(), 5000);
}

void FleetWindowWorld::type(const QString& field, const QString& text) const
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

void FleetWindowWorld::signIn(const QString& user, const QString& password) const
{
    core.session()->askToSignIn(url());
    UPDRAFT_TRY(test::QuickLook::item(w(), "password"), 5000);
    test::Wait::wait(60); // the sheet gives the keyboard to its first empty field, and then to nobody else
    type("user", user);
    type("password", password);
    REQUIRE(test::QuickLook::click(w(), "yes"));
}

SendDesk* FleetWindowWorld::openSend(const QString& action) const
{
    desk()->send();
    UPDRAFT_TRY(test::QuickLook::item(w(), "action"), 5000);
    UPDRAFT_TRY(w()->activeFocusItem() && w()->activeFocusItem()->objectName() == "steps", 5000);

    if (!action.isEmpty())
    {
        desk()->sending()->setAction(action);
    }

    test::QuickLook::settle();
    return desk()->sending();
}
