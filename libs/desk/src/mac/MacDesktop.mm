// macOS: ScreenCaptureKit for the screen, CGEventPost for input. The person grants Screen Recording and Accessibility
// in System Settings; nothing here goes round either.
#include "MacDesktop.h"

#include "MacPointer.h"
#import "UpdraftStreamOutput.h"
#include "updraft/desk/KeyMap.h"

#include <algorithm>
#include <mutex>
#include <thread>
#include <CoreVideo/CoreVideo.h>
#import <AppKit/AppKit.h>
#include <ApplicationServices/ApplicationServices.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <ScreenCaptureKit/ScreenCaptureKit.h>
#include <cmath>

namespace updraft::desk
{

Permissions MacDesktop::permissions()
{
    Permissions permissions;

    if (@available(macOS 12.3, *))
    {
        if (!CGPreflightScreenCaptureAccess())
        {
            permissions.view = kScreen;
        }

        if (!CGPreflightPostEventAccess())
        {
            permissions.control = kInput;
        }
    }
    else
    {
        return
        {
            "unsupported: screen sharing needs macOS 12.3", "unsupported: control needs macOS 12.3", false, false
        };
    }

    permissions.localInput = true;
    permissions.canAsk = !m_unattended; // nobody is there to answer

    if (m_unattended)
    {
        list(permissions);
    }

    return permissions;
}

SessionState MacDesktop::sessionState()
{
    NSDictionary* dictionary = CFBridgingRelease(CGSessionCopyCurrentDictionary());

    if (!dictionary)
    {
        return SessionState::NoUser;
    }

    if (![dictionary[(__bridge NSString*)kCGSessionOnConsoleKey] boolValue] ||
        ![dictionary[(__bridge NSString*)kCGSessionLoginDoneKey] boolValue])
    {
        return SessionState::NoUser;
    }

    return [dictionary[@"CGSSessionScreenIsLocked"] boolValue] ? SessionState::Locked : SessionState::Active;
}

bool MacDesktop::open(Scope scope, std::string* err)
{
    const Permissions currentPermissions = permissions();

    if (!currentPermissions.canAsk &&
        !(currentPermissions.view.empty() && (scope == Scope::View || currentPermissions.control.empty())))
    {
        *err = currentPermissions.view.empty() ? currentPermissions.control : currentPermissions.view;

        return false;
    }

    // one after the other: of two questions at once macOS shows only the first
    if (!currentPermissions.view.empty() && !CGRequestScreenCaptureAccess())
    {
        *err = currentPermissions.view;

        return false;
    }

    if (scope == Scope::Control && !currentPermissions.control.empty() && !CGRequestPostEventAccess())
    {
        *err = currentPermissions.control;

        return false;
    }

    wake();

    const std::lock_guard lock(m_inputLock);

    if (!m_source)
    {
        m_source = CGEventSourceCreate(kCGEventSourceStatePrivate);
    }

    m_open = true;
    return true;
}

void MacDesktop::close()
{
    holdLocal(false);
    stopCapture();
    releaseAll();

    if (m_awake != kIOPMNullAssertionID)
    {
        IOPMAssertionRelease(m_awake);
    }

    m_awake = kIOPMNullAssertionID;

    const std::lock_guard lock(m_inputLock);

    if (m_source)
    {
        CFRelease(m_source);
    }

    m_source = nullptr;
    m_open = false;
}

std::vector<Display> MacDesktop::displays()
{
    std::vector<Display> out;

    for (const CGDirectDisplayID id : ids())
    {
        CGDisplayModeRef mode = CGDisplayCopyDisplayMode(id);
        Display display;
        display.name = "Display " + std::to_string(out.size() + 1);
        display.width = mode ? int(CGDisplayModeGetPixelWidth(mode)) : int(CGDisplayPixelsWide(id));
        display.height = mode ? int(CGDisplayModeGetPixelHeight(mode)) : int(CGDisplayPixelsHigh(id));
        display.primary = CGDisplayIsMain(id);

        if (mode)
        {
            CGDisplayModeRelease(mode);
        }

        out.push_back(std::move(display));
    }

    return out;
}

bool MacDesktop::startCapture(int display, int maxFps, FrameSink sink, std::string* err)
{
    stopCapture();

    const auto all = displays();
    const auto list = ids();

    if (!m_open || display < 0 || std::size_t(display) >= std::min(all.size(), list.size()))
    {
        *err = "no such display";

        return false;
    }

    if (@available(macOS 12.3, *))
    {
        return begin(list[std::size_t(display)], all[std::size_t(display)], maxFps, std::move(sink), err);
    }

    *err = "unsupported";

    return false;
}

void MacDesktop::stopCapture()
{
    m_pointer.reset();

    SCStream* stream = nil;

    {
        const std::lock_guard lock(m_streamLock);

        stream = m_stream;
        m_stream = nil;
        [m_output detach];
        m_output = nil;
    }

    if (!stream)
    {
        return;
    }

    dispatch_semaphore_t done = dispatch_semaphore_create(0);

    [stream stopCaptureWithCompletionHandler:^(NSError*) {
      dispatch_semaphore_signal(done);
    }];
    dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC));
}

bool MacDesktop::inject(const InputEvent& e, std::string* err)
{
    const std::lock_guard lock(m_inputLock);

    if (!m_open || !m_source || !CGPreflightPostEventAccess())
    {
        *err = kInput;

        return false;
    }

    if (!post(e))
    {
        *err = "this key or display does not exist here";

        return false;
    }

    m_held.note(e);
    return true;
}

updraft::desk::Clock::time_point MacDesktop::lastLocalInput()
{
    if (const auto since = m_heldSince.load(); since != updraft::desk::Clock::time_point{})
    {
        return since;
    }

    const double ago = CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateHIDSystemState, kCGAnyInputEventType);

    return updraft::desk::Clock::now() - std::chrono::duration_cast<updraft::desk::Clock::duration>(
                                             std::chrono::duration<double>(std::clamp(ago, 0.0, 1e6)));
}

void MacDesktop::wake()
{
    IOPMAssertionID here = kIOPMNullAssertionID;

    IOPMAssertionDeclareUserActivity(CFSTR("Updraft shares this screen"), kIOPMUserActiveLocal, &here);

    if (m_awake == kIOPMNullAssertionID)
    {
        IOPMAssertionCreateWithName(kIOPMAssertionTypePreventUserIdleDisplaySleep, kIOPMAssertionLevelOn,
                                    CFSTR("Updraft shares this screen"), &m_awake);
    }

    for (int i = 0; i < 30 && CGDisplayIsAsleep(CGMainDisplayID()); ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

void MacDesktop::list(const Permissions& p)
{
    if (p.view.empty() && p.control.empty())
    {
        return;
    }

    if (sessionState() == SessionState::NoUser || m_listed.exchange(true))
    {
        return;
    }

    if (!p.view.empty())
    {
        CGRequestScreenCaptureAccess();
    }

    if (!p.control.empty())
    {
        CGRequestPostEventAccess();
    }
}

std::vector<CGDirectDisplayID> MacDesktop::ids()
{
    CGDirectDisplayID list[16];
    std::uint32_t n = 0;

    if (CGGetActiveDisplayList(16, list, &n) != kCGErrorSuccess)
    {
        n = 0;
    }

    return { list, list + n };
}

API_AVAILABLE(macos(12.3))

bool MacDesktop::begin(CGDirectDisplayID id, const Display& d, int maxFps, FrameSink sink, std::string* err)
{
    SCDisplay* target = shareable(id);

    if (!target)
    {
        *err = kScreen;

        return false;
    }

    const double shrink = std::min(1.0, double(kLongestSide) / std::max(d.width, d.height));
    SCStreamConfiguration* one = [[SCStreamConfiguration alloc] init];
    one.width = std::size_t(d.width * shrink) & ~std::size_t(1);
    one.height = std::size_t(d.height * shrink) & ~std::size_t(1);
    one.minimumFrameInterval = CMTimeMake(1, maxFps);
    one.pixelFormat = kCVPixelFormatType_32BGRA;
    one.showsCursor = m_pointerSink ? NO : YES;
    one.queueDepth = 8; // the slot, the encoder and the last picture each keep one

    auto stopped = [this]
    {
        ended("capture");
    };

    UpdraftStreamOutput* output = [[UpdraftStreamOutput alloc] initWithSink:std::move(sink) stopped:stopped];
    SCContentFilter* filter = [[SCContentFilter alloc] initWithDisplay:target excludingWindows:@[]];
    SCStream* stream = [[SCStream alloc] initWithFilter:filter configuration:one delegate:output];

    NSError* error = nil;
    dispatch_queue_t queue = dispatch_queue_create("updraft.desk.capture", DISPATCH_QUEUE_SERIAL);
    if (![stream addStreamOutput:output type:SCStreamOutputTypeScreen sampleHandlerQueue:queue error:&error])
    {
        *err = "the screen cannot be captured";

        return false;
    }

    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    __block BOOL ok = NO;

    [stream startCaptureWithCompletionHandler:^(NSError* e) {
      ok = e == nil;
      dispatch_semaphore_signal(done);
    }];

    const bool answered = dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC)) == 0;
    if (!answered || !ok)
    {
        [output detach];

        *err = "the screen cannot be captured";

        return false;
    }

    const std::lock_guard lock(m_streamLock);

    m_stream = stream;
    m_output = output;

    if (m_pointerSink)
    {
        m_pointer = std::make_unique<MacPointer>(id, d.width, d.height, m_pointerSink);
    }

    return true;
}

API_AVAILABLE(macos(12.3)) SCDisplay* MacDesktop::shareable(CGDirectDisplayID id)
{
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    __block SCDisplay* found = nil;

    [SCShareableContent getShareableContentExcludingDesktopWindows:NO
                                               onScreenWindowsOnly:YES
                                                 completionHandler:^(SCShareableContent* content, NSError*) {
                                                   for (SCDisplay* d in content.displays)
                                                   {
                                                       if (d.displayID == id)
                                                       {
                                                           found = d;
                                                       }
                                                   }

                                                   dispatch_semaphore_signal(done);
                                                 }];

    if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC)) != 0)
    {
        return nil;
    }

    return found;
}

void MacDesktop::ended(const std::string& reason)
{
    EndedFn f;

    {
        const std::lock_guard lock(m_endedLock);

        f = m_ended;
    }

    if (f)
    {
        f(reason);
    }
}

bool MacDesktop::post(const InputEvent& e)
{
    switch (e.kind)
    {
    case InputEvent::Kind::Move:
        return move(e);
    case InputEvent::Kind::Button:
        return button(e);
    case InputEvent::Kind::Scroll:
        return send(CGEventCreateScrollWheelEvent(m_source, kCGScrollEventUnitLine, 2, int(std::lround(-e.dy)),
                                                  int(std::lround(-e.dx))));
    case InputEvent::Kind::Key:
        return key(e);
    case InputEvent::Kind::Text:
        return text(e.text);
    }

    return false;
}

bool MacDesktop::send(CGEventRef event)
{
    if (!event)
    {
        return false;
    }

    CGEventSetFlags(event, m_flags);
    CGEventPost(kCGSessionEventTap, event);
    CFRelease(event);
    return true;
}

bool MacDesktop::move(const InputEvent& e)
{
    const auto list = ids();

    if (e.display < 0 || std::size_t(e.display) >= list.size())
    {
        return false;
    }

    const CGRect rect = CGDisplayBounds(list[std::size_t(e.display)]);

    m_at = CGPointMake(rect.origin.x + e.x * (rect.size.width - 1), rect.origin.y + e.y * (rect.size.height - 1));

    const CGEventType type = m_buttons & 1   ? kCGEventLeftMouseDragged
                             : m_buttons & 2 ? kCGEventRightMouseDragged
                             : m_buttons     ? kCGEventOtherMouseDragged
                                             : kCGEventMouseMoved;

    return send(CGEventCreateMouseEvent(m_source, type, m_at, m_lastButton));
}

bool MacDesktop::button(const InputEvent& e)
{
    static constexpr CGMouseButton numbers[] =
    {
        kCGMouseButtonLeft, kCGMouseButtonRight, kCGMouseButtonCenter, CGMouseButton(3), CGMouseButton(4)
    };

    const int i = int(e.button);

    const auto now = updraft::desk::Clock::now();
    if (e.down)
    {
        const bool near = std::hypot(m_at.x - m_clickAt.x, m_at.y - m_clickAt.y) < 5;
        const bool again = m_lastButton == numbers[i] && near &&
                           now - m_clicked < std::chrono::duration<double>(NSEvent.doubleClickInterval);

        m_clicks = again ? m_clicks + 1 : 1;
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
    CGEventRef event = CGEventCreateMouseEvent(m_source, type, m_at, numbers[i]);

    if (event)
    {
        CGEventSetIntegerValueField(event, kCGMouseEventClickState, m_clicks);
    }

    return send(event);
}

bool MacDesktop::key(const InputEvent& e)
{
    const auto code = KeyMap::macKey(e.usage);

    if (!code)
    {
        return false;
    }

    const CGEventFlags flag = flagFor(e.usage);
    if (flag)
    {
        m_flags = e.down ? m_flags | flag : m_flags & ~flag;
    }

    return send(CGEventCreateKeyboardEvent(m_source, *code, e.down));
}

CGEventFlags MacDesktop::flagFor(std::uint16_t usage)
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

bool MacDesktop::text(const std::string& utf8)
{
    NSString* one = [[NSString alloc] initWithBytes:utf8.data() length:utf8.size() encoding:NSUTF8StringEncoding];

    if (!one.length)
    {
        return false;
    }

    std::vector<unichar> units(one.length);

    [one getCharacters:units.data() range:NSMakeRange(0, one.length)];

    bool ok = true;

    for (const bool down : { true, false })
    {
        CGEventRef event = CGEventCreateKeyboardEvent(m_source, 0, down);

        if (event)
        {
            CGEventKeyboardSetUnicodeString(event, units.size(), units.data());
        }

        ok = send(event) && ok;
    }

    return ok;
}

} // namespace updraft::desk
