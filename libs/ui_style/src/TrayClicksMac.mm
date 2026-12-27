#include "TrayClicksMac.h"

#include "Guard.h"

#include <AppKit/AppKit.h>
#include <objc/runtime.h>

namespace updraft::ui_style
{

namespace
{

using Clicked = void (^)(id);
using Tracking = void (^)(id, NSNotification*);

}

void TrayClicksMac::guard()
{
    static bool done = false;

    if (done || !NSClassFromString(@"QStatusItemDelegate"))
    {
        return;
    }

    done = true;
    Guard::put<Clicked>("statusItemClicked", ^Clicked(IMP before, SEL s) {
      return [^(id self) {
        if (Guard::isClick())
        {
            reinterpret_cast<void (*)(id, SEL)>(before)(self, s);
        }
      } copy];
    });
    Guard::put<Tracking>("statusItemMenuBeganTracking:", ^Tracking(IMP before, SEL s) {
      return [^(id self, NSNotification* n) {
        if (Guard::isClick())
        {
            reinterpret_cast<void (*)(id, SEL, NSNotification*)>(before)(self, s, n);
        }
      } copy];
    });
}

} // namespace updraft::ui_style
