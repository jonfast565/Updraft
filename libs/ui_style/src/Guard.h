// +--------------------------------------------------------------------------------------------------+
// | File:        Guard.h                                                                             |
// | Description: Puts a check before one of the methods of Qt's delegate that lead to the question.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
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
        Class fromString = NSClassFromString(@"QStatusItemDelegate");
        const SEL result = sel_registerName(selector);
        Method method = fromString ? class_getInstanceMethod(fromString, result) : nullptr;
        if (method)
        {
            method_setImplementation(method,
                                     imp_implementationWithBlock(with(method_getImplementation(method), result)));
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
