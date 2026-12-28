// When a menu bar app has a Dock icon.
#include "../support/QtTestUtil.h"
#include "support/Test.h"
#include "updraft/ui_style/DockIcon.h"

#include <QWindow>

using namespace updraft;

class TstDockIcon
{
public:
    void itIsThereWhileAnyWindowIsOpen()
    {
        const ui_style::DockIcon icon;
        QWindow first;
        QWindow second;

        test::Wait::wait(50);
        REQUIRE(!icon.shown());
        first.show();
        UPDRAFT_TRY(icon.shown(), 5000);
        second.show();
        first.hide();
        test::Wait::wait(50);
        REQUIRE(icon.shown());
        second.hide();
        UPDRAFT_TRY(!icon.shown(), 5000);
        first.show();
        UPDRAFT_TRY(icon.shown(), 5000);
    }

    void aMinimizedWindowKeepsIt()
    {
        const ui_style::DockIcon icon;
        QWindow window;

        window.show();
        window.showMinimized();
        test::Wait::wait(50);
        REQUIRE(icon.shown());
    }

    void bannersAndNoticesDoNotCount()
    {
        const ui_style::DockIcon icon;
        QWindow banner;

        banner.setFlags(Qt::Tool | Qt::FramelessWindowHint);
        banner.show();

        QWindow notice;

        notice.setFlags(Qt::Dialog | Qt::WindowTitleHint);
        notice.show();
        test::Wait::wait(50);
        REQUIRE(!icon.shown());
    }
};

UPDRAFT_CASE(TstDockIcon, itIsThereWhileAnyWindowIsOpen)
UPDRAFT_CASE(TstDockIcon, aMinimizedWindowKeepsIt)
UPDRAFT_CASE(TstDockIcon, bannersAndNoticesDoNotCount)
