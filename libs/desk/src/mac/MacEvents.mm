#include "MacEvents.h"

#include <ApplicationServices/ApplicationServices.h>
#include <Carbon/Carbon.h>

namespace updraft::desk
{

LocalHold::Answer MacEvents::ask(LocalHold& state, CGEventType type, CGEventRef event)
{
    if (CGEventGetIntegerValueField(event, kCGEventSourceUnixProcessID) != 0)
    {
        return LocalHold::Answer::Passes; // a program's, not a hand's
    }

    const auto button = [&](bool down)
    {
        return state.button(std::uint32_t(CGEventGetIntegerValueField(event, kCGMouseEventButtonNumber)), down);
    };

    const auto code = std::uint32_t(CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode));
    switch (type)
    {
    case kCGEventLeftMouseDown:
    case kCGEventRightMouseDown:
    case kCGEventOtherMouseDown:
        return button(true);
    case kCGEventLeftMouseUp:
    case kCGEventRightMouseUp:
    case kCGEventOtherMouseUp:
        return button(false);
    case kCGEventKeyDown:
    case kCGEventKeyUp:
        return state.key(code, code == kVK_Escape, type == kCGEventKeyDown);
    case kCGEventFlagsChanged:
        return modifier(state, code, CGEventGetFlags(event));
    default:
        return state.other();
    }
}

// Shift and its like come as "the flags changed". The lower bits say which of the two keys it is.
LocalHold::Answer MacEvents::modifier(LocalHold& state, std::uint32_t code, CGEventFlags flags)
{
    static constexpr struct
    {
        std::uint32_t code;
        CGEventFlags flag;
    } keys[] =
    {
        { kVK_Shift, 0x2 },
        { kVK_RightShift, 0x4 },
        { kVK_Control, 0x1 },
        { kVK_RightControl, 0x2000 },
        { kVK_Option, 0x20 },
        { kVK_RightOption, 0x40 },
        { kVK_Command, 0x8 },
        { kVK_RightCommand, 0x10 },
        { kVK_Function, kCGEventFlagMaskSecondaryFn }
    };

    for (const auto& k : keys)
    {
        if (k.code == code)
        {
            return state.key(code, false, (flags & k.flag) != 0);
        }
    }

    return state.other();
}

} // namespace updraft::desk
