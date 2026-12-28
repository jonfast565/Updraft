#include "updraft/ui/StayOnTop.h"

#include <QGuiApplication>
#include <QWindow>

#import <AppKit/AppKit.h>

namespace updraft::ui
{

namespace
{

NSWindow* windowOf(QWindow* w)
{
    if (QGuiApplication::platformName() != QLatin1String("cocoa"))
    {
        return nil; // offscreen has no NSView
    }

    return [reinterpret_cast<NSView*>(w->winId()) window];
}

constexpr NSWindowCollectionBehavior kWanted =
    NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary |
    NSWindowCollectionBehaviorStationary | NSWindowCollectionBehaviorIgnoresCycle;

}

void StayOnTop::everywhere(QWindow* w)
{
    NSWindow* window = windowOf(w);

    if (!window)
    {
        return;
    }

    window.collectionBehavior = kWanted; // replaces MoveToActiveSpace, which cannot be combined with it
    window.level = NSStatusWindowLevel;
    window.hidesOnDeactivate = NO;
}

void StayOnTop::front(QWindow* w)
{
    if (NSWindow* window = windowOf(w))
    {
        [window orderFrontRegardless];
    }
}

bool StayOnTop::isEverywhere(QWindow* w)
{
    NSWindow* window = windowOf(w);

    return !window || (window.collectionBehavior & kWanted) == kWanted;
}

} // namespace updraft::ui
