// macOS: ScreenCaptureKit for the screen, CGEventPost for input. The person grants Screen Recording and Accessibility
// in System Settings; nothing here goes round either.
#include "updraft/desk/Desktop.h"
#include "updraft/desk/KeyMap.h"

#include "MacHold.h"
#include "MacPointer.h"
#include "PixelBuffer.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <IOKit/pwr_mgt/IOPMLib.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>

using updraft::desk::Clock;
using updraft::desk::Desktop;

// Hands the stream's frames to a sink. Detached before the stream stops, so a late frame goes nowhere.
@interface UpdraftStreamOutput : NSObject <SCStreamOutput, SCStreamDelegate>
- (instancetype)initWithSink:(Desktop::FrameSink)sink stopped:(std::function<void()>)stopped;
- (void)detach;
@end

@implementation UpdraftStreamOutput
{
    std::mutex _lock;
    Desktop::FrameSink _sink;
    std::function<void()> _stopped;
}

- (instancetype)initWithSink:(Desktop::FrameSink)sink stopped:(std::function<void()>)stopped
{
    if ((self = [super init]))
    {
        _sink = std::move(sink);
        _stopped = std::move(stopped);
    }

    return self;
}

- (void)detach
{
    const std::lock_guard lock(_lock);
    _sink = {};
    _stopped = {};
}

- (void)stream:(SCStream*)stream didOutputSampleBuffer:(CMSampleBufferRef)sample ofType:(SCStreamOutputType)type
{
    if (type != SCStreamOutputTypeScreen || !CMSampleBufferIsValid(sample))
    {
        return;
    }

    NSArray* attachments = (__bridge NSArray*)CMSampleBufferGetSampleAttachmentsArray(sample, false);
    NSNumber* status = attachments.firstObject[SCStreamFrameInfoStatus];
    CVPixelBufferRef buffer = CMSampleBufferGetImageBuffer(sample);

    if (status.integerValue != SCFrameStatusComplete || !buffer)
    {
        return; // idle: nothing on the screen changed
    }

    updraft::desk::Frame f;
    f.image = std::make_shared<updraft::desk::PixelBufferImage>(buffer);
    f.captured = Clock::now();
    const std::lock_guard lock(_lock);

    if (_sink)
    {
        _sink(std::move(f));
    }
}

- (void)stream:(SCStream*)stream didStopWithError:(NSError*)error
{
    const std::lock_guard lock(_lock);

    if (_stopped)
    {
        _stopped();
    }
}

@end

namespace updraft::desk
{

namespace
{

constexpr int kLongestSide = 2560; // larger (Retina) screens are scaled by the system, on the GPU

class MacDesktop final : public Desktop
{
public:
    explicit MacDesktop(bool unattended = false)
        : m_unattended(unattended)
    {}

    ~MacDesktop() override { close(); }

    std::string backend() const override { return "macos"; }

    // Only looks: neither call shows a prompt.
    Permissions permissions() override
    {
        Permissions p;

        if (@available(macOS 12.3, *))
        {
            if (!CGPreflightScreenCaptureAccess())
            {
                p.view = kScreen;
            }

            if (!CGPreflightPostEventAccess())
            {
                p.control = kInput;
            }
        }
        else
        {
            return
            {
                "unsupported: screen sharing needs macOS 12.3", "unsupported: control needs macOS 12.3", false, false
            };
        }

        p.localInput = true;
        p.canAsk = !m_unattended; // nobody is there to answer

        if (m_unattended)
        {
            list(p);
        }

        return p;
    }

    SessionState sessionState() override
    {
        NSDictionary* s = CFBridgingRelease(CGSessionCopyCurrentDictionary());

        if (!s)
        {
            return SessionState::NoUser;
        }

        if (![s[(__bridge NSString*)kCGSessionOnConsoleKey] boolValue] ||
            ![s[(__bridge NSString*)kCGSessionLoginDoneKey] boolValue])
        {
            return SessionState::NoUser;
        }

        return [s[@"CGSSessionScreenIsLocked"] boolValue] ? SessionState::Locked : SessionState::Active;
    }

    // The person has said yes here; if macOS has not been told yet, it now asks them itself.
    bool open(Scope scope, std::string* err) override
    {
        const Permissions p = permissions();

        if (!p.canAsk && !(p.view.empty() && (scope == Scope::View || p.control.empty())))
        {
            *err = p.view.empty() ? p.control : p.view;
            return false;
        }

        // one after the other: of two questions at once macOS shows only the first
        if (!p.view.empty() && !CGRequestScreenCaptureAccess())
        {
            *err = p.view;
            return false;
        }

        if (scope == Scope::Control && !p.control.empty() && !CGRequestPostEventAccess())
        {
            *err = p.control;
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

    void close() override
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

    std::vector<Display> displays() override
    {
        std::vector<Display> out;

        for (const CGDirectDisplayID id : ids())
        {
            CGDisplayModeRef mode = CGDisplayCopyDisplayMode(id);
            Display d;
            d.name = "Display " + std::to_string(out.size() + 1);
            d.width = mode ? int(CGDisplayModeGetPixelWidth(mode)) : int(CGDisplayPixelsWide(id));
            d.height = mode ? int(CGDisplayModeGetPixelHeight(mode)) : int(CGDisplayPixelsHigh(id));
            d.primary = CGDisplayIsMain(id);

            if (mode)
            {
                CGDisplayModeRelease(mode);
            }

            out.push_back(std::move(d));
        }

        return out;
    }

    bool startCapture(int display, int maxFps, FrameSink sink, std::string* err) override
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

    bool pointerApart(PointerSink sink) override
    {
        m_pointerSink = std::move(sink);
        return m_pointerSink != nullptr;
    }

    void stopCapture() override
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

    bool inject(const InputEvent& e, std::string* err) override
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

    void releaseAll() override
    {
        const std::lock_guard lock(m_inputLock);

        for (const InputEvent& e : m_held.takeReleases())
        {
            post(e);
        }
    }

    // The hardware's own state: what is posted below goes in at the session, above it.
    // Held, it goes nowhere, but the hardware's clock still counts it: what counts then is what came before.
    LocalInput holdLocal(bool on) override
    {
        const auto before = m_heldSince.load() == Clock::time_point{} ? lastLocalInput() : m_heldSince.load();
        const LocalInput now = m_hold.hold(on);
        m_heldSince = now == LocalInput::Held ? before : Clock::time_point{};
        return now;
    }

    Clock::time_point lastLocalInput() override
    {
        if (const auto t = m_heldSince.load(); t != Clock::time_point{})
        {
            return t;
        }

        const double ago =
            CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateHIDSystemState, kCGAnyInputEventType);
        return Clock::now() -
               std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(std::clamp(ago, 0.0, 1e6)));
    }

    void onEnded(EndedFn f) override
    {
        const std::lock_guard lock(m_endedLock);
        m_ended = std::move(f);
    }

private:
    // A display that sleeps has nothing to capture: it is woken, and stays on until close().
    void wake()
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

    IOPMAssertionID m_awake = kIOPMNullAssertionID;

    // Once macOS was asked, Updraft is in its lists, and whoever owns this Mac has a switch to turn on there. Nobody waits for that here.
    void list(const Permissions& p)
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

    std::atomic<bool> m_listed{ false };

    static constexpr const char* kScreen =
        "allow Updraft in System Settings, Privacy & Security, Screen & System Audio Recording";
    static constexpr const char* kInput =
        "allow Updraft in System Settings, Privacy & Security, Accessibility (macOS 27: Device Control and Data Access)";

    static std::vector<CGDirectDisplayID> ids()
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

    bool begin(CGDirectDisplayID id, const Display& d, int maxFps, FrameSink sink, std::string* err)
    {
        SCDisplay* target = shareable(id);

        if (!target)
        {
            *err = kScreen;
            return false;
        }

        const double shrink = std::min(1.0, double(kLongestSide) / std::max(d.width, d.height));
        SCStreamConfiguration* c = [[SCStreamConfiguration alloc] init];
        c.width = std::size_t(d.width * shrink) & ~std::size_t(1);
        c.height = std::size_t(d.height * shrink) & ~std::size_t(1);
        c.minimumFrameInterval = CMTimeMake(1, maxFps);
        c.pixelFormat = kCVPixelFormatType_32BGRA;
        c.showsCursor = m_pointerSink ? NO : YES;
        c.queueDepth = 8; // the slot, the encoder and the last picture each keep one
        auto stopped = [this]
        {
            ended("capture");
        };

        UpdraftStreamOutput* output = [[UpdraftStreamOutput alloc] initWithSink:std::move(sink) stopped:stopped];
        SCContentFilter* filter = [[SCContentFilter alloc] initWithDisplay:target excludingWindows:@[]];
        SCStream* stream = [[SCStream alloc] initWithFilter:filter configuration:c delegate:output];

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

    API_AVAILABLE(macos(12.3)) static SCDisplay* shareable(CGDirectDisplayID id)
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

    void ended(const std::string& reason)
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

    // ---------- input; m_inputLock is held ----------

    bool post(const InputEvent& e)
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

    bool send(CGEventRef event)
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

    bool move(const InputEvent& e)
    {
        const auto list = ids();

        if (e.display < 0 || std::size_t(e.display) >= list.size())
        {
            return false;
        }

        const CGRect b = CGDisplayBounds(list[std::size_t(e.display)]);
        m_at = CGPointMake(b.origin.x + e.x * (b.size.width - 1), b.origin.y + e.y * (b.size.height - 1));
        const CGEventType type = m_buttons & 1   ? kCGEventLeftMouseDragged
                                 : m_buttons & 2 ? kCGEventRightMouseDragged
                                 : m_buttons     ? kCGEventOtherMouseDragged
                                                 : kCGEventMouseMoved;
        return send(CGEventCreateMouseEvent(m_source, type, m_at, m_lastButton));
    }

    // Apps count a double click from the event itself, so clicks close in time and place are numbered here.
    bool button(const InputEvent& e)
    {
        static constexpr CGMouseButton numbers[] =
        {
            kCGMouseButtonLeft, kCGMouseButtonRight, kCGMouseButtonCenter, CGMouseButton(3), CGMouseButton(4)
        };

        const int i = int(e.button);

        const auto now = Clock::now();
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

    bool key(const InputEvent& e)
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

    static CGEventFlags flagFor(std::uint16_t usage)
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

    bool text(const std::string& utf8)
    {
        NSString* s = [[NSString alloc] initWithBytes:utf8.data() length:utf8.size() encoding:NSUTF8StringEncoding];

        if (!s.length)
        {
            return false;
        }

        std::vector<unichar> units(s.length);
        [s getCharacters:units.data() range:NSMakeRange(0, s.length)];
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

    const bool m_unattended;
    std::mutex m_streamLock, m_inputLock, m_endedLock;
    SCStream* m_stream = nil;
    UpdraftStreamOutput* m_output = nil;
    EndedFn m_ended;
    PointerSink m_pointerSink; // the session's thread, like the next
    std::unique_ptr<MacPointer> m_pointer;
    std::atomic<bool> m_open{ false };
    MacHold m_hold
    {
        [this]
        {
            ended("ended-here");
        }
    };
    std::atomic<Clock::time_point> m_heldSince
    {
        Clock::time_point{}
    };
    CGEventSourceRef m_source = nullptr;
    HeldInput m_held;
    CGEventFlags m_flags = 0;
    CGPoint m_at{ 0, 0 }, m_clickAt{ -100, -100 };
    CGMouseButton m_lastButton = kCGMouseButtonLeft;
    unsigned m_buttons = 0;
    int m_clicks = 0;
    Clock::time_point m_clicked{};
};

} // namespace

std::unique_ptr<Desktop> Backends::make(const std::string&)
{
    return std::make_unique<MacDesktop>();
}

// The same calls reach the lock screen and, from the sign-in screen's own session, that one too.
std::unique_ptr<Desktop> Backends::unattended()
{
    NSApplicationLoad(); // no app runs here, and the window server is needed all the same
    return std::make_unique<MacDesktop>(true);
}

} // namespace updraft::desk
