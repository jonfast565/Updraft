// The script IDE from the console's menu: a window of its own, one of them, and its text stays while it is closed.
#include "../support/QuickLook.h"
#include "support/Test.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/quick_style/WindowPlace.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QWindow>

using namespace updraft;

class TstFleetIde
{
public:
    void itOpensFromTheSoftwarePage()
    {
        QTemporaryDir dir;
        QSettings settings(dir.filePath("s.ini"), QSettings::IniFormat);
        fleet_ui::QtFleetClient client;
        fleet_ui::ConsoleCore core(&client);
        fleet_ui::FleetWindow console(&core);

        console.keepIn(&settings);
        console.show();
        console.desk()->setPlace(fleet_ui::ConsoleDesk::Software);
        test::QuickLook::settle();
        REQUIRE(!test::QuickLook::item(console.window(), "noSoftware")); // it says to sign in instead
        test::QuickLook::snapBoth(console.window(), "software-3-signed-out");
        REQUIRE(
            test::QuickLook::click(console.window(), "openIde")); // without a server, too; the Mac's menu does the same

        ide_ui::IdeWindow* ide = console.openIde();

        REQUIRE(ide->window()->isVisible());
        ide->desk()->text()->setText("Product \"mine\"\n");
        ide->window()->close();
        REQUIRE((!ide->window()->isVisible() && console.window()->isVisible()));
        console.desk()->openIde();
        UPDRAFT_COMPARE(console.openIde(), ide);
        REQUIRE(ide->window()->isVisible());
        UPDRAFT_COMPARE(ide->desk()->text()->text(), QString("Product \"mine\"\n"));
    }

    // Each window comes back where it was, and as large.
    void windowsComeBackWhereTheyWere()
    {
        using quick_style::WindowPlace;
        QTemporaryDir dir;
        QSettings settings(dir.filePath("s.ini"), QSettings::IniFormat);
        const QRect place(140, 150, 700, 500); // well below a Mac's menu bar

        const auto open = [&]
        {
            auto window = std::make_unique<QWindow>();

            window->resize(300, 200);
            WindowPlace::keep(&settings, "windows/one", *window);
            WindowPlace::bring(*window);
            return window;
        };

        auto first = open();

        UPDRAFT_COMPARE(first->size(), QSize(300, 200));
        first->setGeometry(place);
        first->close();
        first = open();
        UPDRAFT_COMPARE(first->geometry(), place);

        const auto second = open(); // not right on top of the first

        UPDRAFT_COMPARE(second->size(), place.size());
        REQUIRE(second->position() != first->position());
        second->close();
        first->setGeometry(place);
        first->showMaximized();
        WindowPlace::bring(*first); // a click on the tray does not make it small
        REQUIRE(first->windowStates().testFlag(Qt::WindowMaximized));
        first->close();
        first = open();
        REQUIRE(first->windowStates().testFlag(Qt::WindowMaximized));
        first->close();
        settings.setValue("windows/one", QRect(90000, 90000, 700, 500)); // on a screen that is gone
        settings.setValue("windows/one-maximized", false);
        first = open();
        UPDRAFT_COMPARE(first->size(), QSize(300, 200));
        first->close();

        QWindow none;

        WindowPlace::keep(nullptr, "windows/two", none);
        none.show();
        none.close();
        REQUIRE(!settings.contains("windows/two"));
    }
};

UPDRAFT_CASE(TstFleetIde, itOpensFromTheSoftwarePage)
UPDRAFT_CASE(TstFleetIde, windowsComeBackWhereTheyWere)
