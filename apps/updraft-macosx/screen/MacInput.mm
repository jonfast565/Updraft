#include "MacInput.h"

#include "../src/SteadyTime.h"
#include "SystemCall.h"
#include "updraft/desk/KeyMap.h"

#import <Cocoa/Cocoa.h>

#include <cmath>
#include <vector>

namespace updraft::macosx
{

using desk::InputEvent;

MacInput::MacInput()
    : m_source(CGEventSourceCreate(kCGEventSourceStatePrivate)),
      m_at(CGPointZero),
      m_clickAt(CGPointZero)
{}

MacInput::~MacInput()
{
    release();

    if (m_source)
    {
        CFRelease(m_source);
    }
}

bool MacInput::allowed()
{
    using Asks = bool();

    if (const auto may = SystemCall::find<Asks>("CGPreflightPostEventAccess"))
    {
        return may();
    }

    constexpr double kMojave = 1671; // AppKit's number in 10.14
    const auto trusted = SystemCall::find<Boolean()>("AXIsProcessTrusted");

    return NSAppKitVersionNumber < kMojave || !trusted || trusted();
}

bool MacInput::inject(const InputEvent& e)
{
    if (!post(e))
    {
        return false;
    }

    m_held.note(e);
    return true;
}

void MacInput::release()
{
    const auto let = [this](const InputEvent& e)
    {
        return post(e);
    };

    m_held.release(let);
}

bool MacInput::post(const InputEvent& e)
{
    switch (e.kind)
    {
    case InputEvent::Kind::Move:
        return move(e);
    case InputEvent::Kind::Button:
        return button(e);
    case InputEvent::Kind::Scroll:
        return scroll(e);
    case InputEvent::Kind::Key:
        return key(e);
    case InputEvent::Kind::Text:
        return text(e.text);
    }

    return false;
}

bool MacInput::send(CGEventRef event)
{
    if (!event)
    {
        return false;
    }

    CGEventSetFlags(event, m_flags);
    CGEventPost(kCGHIDEventTap, event);
    CFRelease(event);
    return true;
}

bool MacInput::move(const InputEvent& e)
{
    const CGRect all = CGDisplayBounds(CGMainDisplayID());

    m_at = CGPointMake(all.origin.x + e.x * (all.size.width - 1), all.origin.y + e.y * (all.size.height - 1));

    const CGEventType type = m_buttons & 1   ? kCGEventLeftMouseDragged
                             : m_buttons & 2 ? kCGEventRightMouseDragged
                             : m_buttons     ? kCGEventOtherMouseDragged
                                             : kCGEventMouseMoved;

    return send(CGEventCreateMouseEvent(m_source, type, m_at, m_lastButton));
}

bool MacInput::button(const InputEvent& e)
{
    constexpr std::uint64_t kDouble = 500; // milliseconds between two clicks that are one double click

    static const CGMouseButton numbers[] =
    {
        kCGMouseButtonLeft, kCGMouseButtonRight, kCGMouseButtonCenter, CGMouseButton(3), CGMouseButton(4)
    };

    const int i = int(e.button);

    if (i < 0 || i >= 5)
    {
        return false;
    }

    if (e.down)
    {
        const std::uint64_t now = SteadyTime::milliseconds();
        const bool near = std::hypot(m_at.x - m_clickAt.x, m_at.y - m_clickAt.y) < 5;

        m_clicks = m_lastButton == numbers[i] && near && now - m_clicked < kDouble ? m_clicks + 1 : 1;
        m_clicked = now;
        m_clickAt = m_at;
        m_buttons |= 1u << i;
    }
    else
    {
        m_buttons &= ~(1u << i);
    }

    m_lastButton = numbers[i];

    const CGEventType type = i == 0   ? (e.down ? kCGEventLeftMouseDown : kCGEventLeftMouseUp)
                             : i == 1 ? (e.down ? kCGEventRightMouseDown : kCGEventRightMouseUp)
                                      : (e.down ? kCGEventOtherMouseDown : kCGEventOtherMouseUp);
    const CGEventRef event = CGEventCreateMouseEvent(m_source, type, m_at, numbers[i]);

    if (event)
    {
        CGEventSetIntegerValueField(event, kCGMouseEventClickState, m_clicks);
    }

    return send(event);
}

// 10.4 has only the older of the two.
bool MacInput::scroll(const InputEvent& e)
{
    using Create = CGEventRef(CGEventSourceRef, CGScrollEventUnit, std::uint32_t, std::int32_t, ...);
    using Post = CGError(std::uint32_t, std::int32_t, ...);
    const int down = int(std::lround(-e.dy));
    const int right = int(std::lround(-e.dx));

    if (const auto create = SystemCall::find<Create>("CGEventCreateScrollWheelEvent"))
    {
        return send(create(m_source, kCGScrollEventUnitLine, 2, down, right));
    }

    const auto post = SystemCall::find<Post>("CGPostScrollWheelEvent");

    return post && post(2, down, right) == kCGErrorSuccess;
}

CGEventFlags MacInput::flagFor(std::uint16_t usage)
{
    switch (usage)
    {
    case 0xE0:
    case 0xE4:
        return kCGEventFlagMaskControl;
    case 0xE1:
    case 0xE5:
        return kCGEventFlagMaskShift;
    case 0xE2:
    case 0xE6:
        return kCGEventFlagMaskAlternate;
    case 0xE3:
    case 0xE7:
        return kCGEventFlagMaskCommand;
    default:
        return 0;
    }
}

bool MacInput::key(const InputEvent& e)
{
    const auto code = desk::KeyMap::macKey(e.usage);

    if (!code)
    {
        return false;
    }

    const CGEventFlags flag = flagFor(e.usage);

    m_flags = e.down ? m_flags | flag : m_flags & ~flag;
    return send(CGEventCreateKeyboardEvent(m_source, CGKeyCode(*code), e.down));
}

bool MacInput::text(const std::string& utf8)
{
    NSString* one = [[[NSString alloc] initWithBytes:utf8.data() length:utf8.size()
                                            encoding:NSUTF8StringEncoding] autorelease];

    if ([one length] == 0)
    {
        return false;
    }

    std::vector<unichar> units([one length]);

    [one getCharacters:units.data()];

    bool ok = true;

    for (const bool down : { true, false })
    {
        const CGEventRef event = CGEventCreateKeyboardEvent(m_source, 0, down);

        if (event)
        {
            CGEventKeyboardSetUnicodeString(event, units.size(), units.data());
        }

        ok = send(event) && ok;
    }

    return ok;
}

} // namespace updraft::macosx
