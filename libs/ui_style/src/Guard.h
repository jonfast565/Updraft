// +--------------------------------------------------------------------------------------------------+
// | File:        Guard.h                                                                             |
// | Description: Puts a check before one of the methods of Qt's delegate that lead to the question.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <AppKit/AppKit.h>
#include <objc/runtime.h>

namespace updraft::ui_style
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

} // namespace updraft::ui_style
