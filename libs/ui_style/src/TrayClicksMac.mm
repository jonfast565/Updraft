#include "TrayClicksMac.h"

#import <AppKit/AppKit.h>
#import <objc/runtime.h>

namespace updraft::ui_style
{

namespace
{

// Puts a check before one of the methods of Qt's delegate that lead to the question.
class Guard
{
public:
    template <typename Block>
    static void put(const char* selector, Block (^with)(IMP before, SEL s))
    {
        Class c = NSClassFromString(@"QStatusItemDelegate");
        const SEL s = sel_registerName(selector);
        Method m = c ? class_getInstanceMethod(c, s) : nullptr;
        if (m)
        {
            method_setImplementation(m, imp_implementationWithBlock(with(method_getImplementation(m), s)));
        }
    }

    static bool isClick()
    {
        constexpr NSEventMask clicks = NSEventMaskLeftMouseDown | NSEventMaskLeftMouseUp | NSEventMaskRightMouseDown |
                                       NSEventMaskRightMouseUp | NSEventMaskOtherMouseDown | NSEventMaskOtherMouseUp;
        NSEvent* now = NSApp.currentEvent;
        return now && (NSEventMaskFromType(now.type) & clicks) != 0;
    }
};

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
