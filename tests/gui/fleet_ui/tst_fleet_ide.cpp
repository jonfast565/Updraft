// The script IDE from the console's menu: a window of its own, one of them, and its text stays while it is closed.
#include "../support/QuickLook.h"
#include "updraft/fleet_ui/FleetWindow.h"

#include <QSettings>
#include <QTemporaryDir>

using namespace updraft;

class TstFleetIde {
public:
    void itOpensFromTheSoftwarePage()
    {
        QTemporaryDir dir;
        QSettings settings(dir.filePath("s.ini"), QSettings::IniFormat);
        fleet_ui::QtFleetClient client;
        fleet_ui::ConsoleCore core(&client);
        fleet_ui::FleetWindow console(&core);
        console.setIdeSettings(&settings);
        console.show();
        console.desk()->setPlace(fleet_ui::ConsoleDesk::Software);
        test::QuickLook::settle();
        REQUIRE(!test::QuickLook::item(console.window(), "noSoftware"));   // it says to sign in instead
        test::QuickLook::snapBoth(console.window(), "software-3-signed-out");
        REQUIRE(test::QuickLook::click(console.window(), "openIde"));   // without a server, too; the Mac's menu does the same
        ide_ui::IdeWindow *ide = console.openIde();
        REQUIRE(ide->window()->isVisible());
        ide->desk()->text()->setText("Product \"mine\"\n");
        ide->window()->close();
        REQUIRE((!ide->window()->isVisible() && console.window()->isVisible()));
        console.desk()->openIde();
        UPDRAFT_COMPARE(console.openIde(), ide);
        REQUIRE(ide->window()->isVisible());
        UPDRAFT_COMPARE(ide->desk()->text()->text(), QString("Product \"mine\"\n"));
    }
};

UPDRAFT_CASE(TstFleetIde, itOpensFromTheSoftwarePage)
