#include "NewFleetQuickWorld.h"

#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "updraft/base/Base32.h"
#include "updraft/base/Totp.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/FleetWindow.h"

#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::fleet_ui;

NewFleetQuickWorld::NewFleetQuickWorld()
{
    keys::KeyRing::use(std::make_unique<keys::KeyRing>(store, std::string()));
    core.session()->setStore(&sessions);

    const auto open = [](const QUrl&)
    {
        return false;
    };

    core.session()->setBrowser(open);
    made = std::make_unique<FleetWindow>(&core);

    const auto make = [this]
    {
        return std::make_unique<fleet_setup::NewFleet>(
            fleet_setup::NewFleet::Place
            {
                FLEET_SERVER_EXE,
                folder(),
                server,
                base::PasswordHash::cheapest(),
                port
            },
            keys::KeyRing::shared(), keys::KnownFleet::shared());
    };

    desk()->setMake(make);

    const auto pick = [this](const QString&, bool)
    {
        return picked;
    };

    desk()->setPick(pick);
    made->show();
    UPDRAFT_TRY(w()->isActive(), 5000);
}

void NewFleetQuickWorld::type(const char* field, const QString& text) const
{
    UPDRAFT_TRY_MESSAGE(item(field), field, 5000);
    test::Wait::wait(60);
    item(field)->forceActiveFocus();
    QTest::keyClick(w(), Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(w(), Qt::Key_Backspace);

    for (const QChar c : text)
    {
        QTest::keyClick(w(), c.toLatin1());
    }

    test::QuickLook::settle();
}

void NewFleetQuickWorld::secondFactor() const
{
    UPDRAFT_TRY(me()->step() == MyAccountDesk::Factor && item("myPassword"), 5000);
    type("myPassword", kPassword);
    click("yes");
    UPDRAFT_TRY(me()->step() == MyAccountDesk::FactorKey, 10000);

    const std::string secret = base::Base32::decode(me()->key().toStdString()).value();

    type("myCode",
         QString::fromStdString(base::Totp::code(
             secret,
             base::Totp::stepAt(
                 std::chrono::duration_cast<std::chrono::seconds>(base::Time::now().time_since_epoch()).count()))));
    click("yes");
    UPDRAFT_TRY(item("recoveryCodes"), 10000);
    click("keptCodes");
    click("goOn");
    UPDRAFT_TRY(item("whoIAm"), 5000);
    click("putAway"); // closes My account
}
