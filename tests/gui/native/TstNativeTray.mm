// Native macOS: a tray icon's menu that opens while the event of the moment is not a click, as on macOS 27. Shows an
// icon in the menu bar for a moment, so it only runs with UPDRAFT_NATIVE_TESTS=1.
#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "support/Test.h"
#include "updraft/ui_style/TrayMenu.h"

#include <QGuiApplication>
#include <QMenu>
#include <QPixmap>
#include <QSignalSpy>
#include <QSystemTrayIcon>
#import <AppKit/AppKit.h>
#include <QIcon>
#include <QString>

using namespace updraft;

namespace
{

// Makes `e` the application's current event.
void nowIs(NSEvent* e)
{
    [NSApp postEvent:e atStart:YES];
    [NSApp nextEventMatchingMask:NSEventMaskAny
                       untilDate:[NSDate dateWithTimeIntervalSinceNow:1]
                          inMode:NSDefaultRunLoopMode
                         dequeue:YES];
}

// What macOS says when it begins to show the menu. An exception here is what leaves the icon dead.
bool opens(QMenu* menu)
{
    @try
    {
        [NSNotificationCenter.defaultCenter postNotificationName:NSMenuDidBeginTrackingNotification
                                                          object:menu->toNSMenu()];
        return true;
    }
    @catch (NSException*)
    {
        return false;
    }
}

}

class TstNativeTray
{
public:
    void aMenuOpensWhateverTheEventOfTheMomentIs()
    {
        if (qEnvironmentVariable("UPDRAFT_NATIVE_TESTS") != "1")
        {
            UPDRAFT_SKIP("shows an icon in this Mac's menu bar; run with UPDRAFT_NATIVE_TESTS=1");
        }

        UPDRAFT_COMPARE(QGuiApplication::platformName(), QString("cocoa"));

        QMenu menu;

        menu.addAction("One");

        QPixmap square(16, 16);

        square.fill(Qt::black);

        QSystemTrayIcon tray{ QIcon(square) };
        const auto openWindow = [] {};

        ui_style::TrayMenu::attach(&tray, &menu, openWindow);
        tray.show();

        QSignalSpy clicked(&tray, &QSystemTrayIcon::activated);

        nowIs([NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                 location:NSZeroPoint
                            modifierFlags:0
                                timestamp:0
                             windowNumber:0
                                  context:nil
                                  subtype:0
                                    data1:0
                                    data2:0]);
        UPDRAFT_COMPARE(int(NSApp.currentEvent.type), int(NSEventTypeApplicationDefined));
        REQUIRE(opens(&menu));
        UPDRAFT_COMPARE(clicked.size(), 0);

        nowIs([NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
                                 location:NSZeroPoint
                            modifierFlags:0
                                timestamp:0
                             windowNumber:0
                                  context:nil
                              eventNumber:0
                               clickCount:1
                                 pressure:1]);
        REQUIRE(opens(&menu));
        UPDRAFT_COMPARE(clicked.size(), 1); // a real click is still told
    }
};

UPDRAFT_CASE(TstNativeTray, aMenuOpensWhateverTheEventOfTheMomentIs)
