// What a Mac's own mouse and keyboard may do while somebody controls it, decided about made-up events. Nothing is
// posted and no tap is installed.
#include "../../libs/desk/src/mac/MacEvents.h"
#include "support/Test.h"

#include <Carbon/Carbon.h>

using namespace updraft::desk;
using A = LocalHold::Answer;

class TstMacHold
{
public:
    static A ask(LocalHold& h, CGEventRef e, bool hand = true)
    {
        CGEventSetIntegerValueField(e, kCGEventSourceUnixProcessID, hand ? 0 : 4711);
        const A a = MacEvents::ask(h, CGEventGetType(e), e);
        CFRelease(e);
        return a;
    }

    static CGEventRef key(CGKeyCode code, bool down) { return CGEventCreateKeyboardEvent(nullptr, code, down); }

    static CGEventRef shift(CGKeyCode code, CGEventFlags flags)
    {
        CGEventRef e = CGEventCreateKeyboardEvent(nullptr, code, true);
        CGEventSetType(e, kCGEventFlagsChanged);
        CGEventSetFlags(e, flags);
        return e;
    }

    static CGEventRef mouse(CGEventType type, CGMouseButton b = kCGMouseButtonLeft)
    {
        return CGEventCreateMouseEvent(nullptr, type, CGPointMake(5, 5), b);
    }

    void onlyAHandsEventsAreHeld()
    {
        LocalHold h;
        REQUIRE((ask(h, key(kVK_ANSI_A, true)) == A::Passes && ask(h, mouse(kCGEventMouseMoved)) == A::Passes));
        REQUIRE(ask(h, shift(kVK_RightShift, kCGEventFlagMaskShift | 0x4)) == A::Passes); // down when it begins
        h.set(true);
        REQUIRE((ask(h, mouse(kCGEventMouseMoved)) == A::Swallowed &&
                 ask(h, mouse(kCGEventLeftMouseDragged)) == A::Swallowed));
        REQUIRE((ask(h, mouse(kCGEventLeftMouseDown)) == A::Swallowed &&
                 ask(h, mouse(kCGEventLeftMouseUp)) == A::Swallowed));
        REQUIRE((ask(h, mouse(kCGEventRightMouseDown, kCGMouseButtonRight)) == A::Swallowed &&
                 ask(h, mouse(kCGEventLeftMouseUp)) == A::Passes)); // another button's
        REQUIRE((ask(h, key(kVK_ANSI_A, true)) == A::Swallowed && ask(h, key(kVK_ANSI_A, false)) == A::Swallowed));
        REQUIRE((ask(h, key(kVK_ANSI_A, true), false) == A::Passes &&
                 ask(h, mouse(kCGEventMouseMoved), false) == A::Passes));                     // a program's
        REQUIRE(ask(h, shift(kVK_Shift, kCGEventFlagMaskShift | 0x2 | 0x4)) == A::Swallowed); // the other shift
        REQUIRE(ask(h, shift(kVK_RightShift, kCGEventFlagMaskShift | 0x2)) == A::Passes);     // the first one is let go
        REQUIRE(ask(h, shift(kVK_Shift, 0)) == A::Swallowed);

        for (int i = 0; i < 2; ++i)
        {
            REQUIRE((ask(h, key(kVK_Escape, true)) == A::Swallowed && ask(h, key(kVK_Escape, false)) == A::Swallowed));
        }

        REQUIRE((ask(h, key(kVK_Escape, true)) == A::Out && !h.on()));
        REQUIRE(ask(h, mouse(kCGEventMouseMoved)) == A::Passes);
    }
};

UPDRAFT_CASE(TstMacHold, onlyAHandsEventsAreHeld)
