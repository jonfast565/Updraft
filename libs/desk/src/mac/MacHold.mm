#include "MacHold.h"

#include "MacEvents.h"

#include <atomic>
#include <future>
#include <thread>
#include <ApplicationServices/ApplicationServices.h>
#include <Carbon/Carbon.h>

namespace updraft::desk
{

struct MacHold::Tap
{
    LocalHold state;
    std::function<void()> out;
    std::thread thread;
    CFRunLoopRef loop = nullptr;
    CFMachPortRef port = nullptr;
    std::atomic<bool> going{ true };

    explicit Tap(std::function<void()> f)
        : out(std::move(f))
    {}

    ~Tap()
    {
        state.set(false);

        if (!thread.joinable())
        {
            return;
        }

        going = false;
        CFRunLoopStop(loop);
        thread.join();
        CFRelease(loop);
    }

    bool start()
    {
        std::promise<bool> ready;
        auto ok = ready.get_future();

        auto work = [this, r = std::move(ready)]() mutable
        {
            run(std::move(r));
        };

        thread = std::thread(std::move(work));
        return ok.get();
    }

private:
    void run(std::promise<bool> ready)
    {
        loop = CFRunLoopGetCurrent();
        CFRetain(loop);

        CGEventMask mask = 0;

        for (const int type : { 1, 2, 3, 4, 5, 6, 7, 10, 11, 12, 22, 25, 26, 27, 29, 30, 31, 32 })
        {
            mask |= CGEventMaskBit(type); // mouse, keys, wheel, and a trackpad's gestures
        }

        port =
            CGEventTapCreate(kCGHIDEventTap, kCGHeadInsertEventTap, kCGEventTapOptionDefault, mask, &Tap::seen, this);

        if (!port)
        {
            return ready.set_value(false);
        }

        CFRunLoopSourceRef source = CFMachPortCreateRunLoopSource(nullptr, port, 0);

        CFRunLoopAddSource(loop, source, kCFRunLoopCommonModes);
        ready.set_value(true);

        while (going)
        {
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.25, false); // a stop may come before it runs
        }

        CFMachPortInvalidate(port);
        CFRelease(source);
        CFRelease(port);
    }

    static CGEventRef seen(CGEventTapProxy, CGEventType type, CGEventRef event, void* self)
    {
        return static_cast<Tap*>(self)->passes(type, event) ? event : nullptr;
    }

    bool passes(CGEventType type, CGEventRef event)
    {
        if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput)
        {
            if (state.on())
            {
                CGEventTapEnable(port, true);
            }

            return true;
        }

        const LocalHold::Answer answer = MacEvents::ask(state, type, event);

        if (answer == LocalHold::Answer::Out)
        {
            out();
        }

        return answer == LocalHold::Answer::Passes;
    }
};

MacHold::MacHold(std::function<void()> out)
    : m_out(std::move(out))
{}

MacHold::~MacHold() = default;

// While a password field has the keyboard, macOS shows no tap what is typed: Escape couldn't be seen, so nothing is
// held then.
LocalInput MacHold::hold(bool on)
{
    if (!on || IsSecureEventInputEnabled())
    {
        if (m_tap)
        {
            CGAssociateMouseAndMouseCursorPosition(true);
        }

        m_tap.reset();
        return LocalInput::Free;
    }

    if (!m_tap)
    {
        m_tap = std::make_unique<Tap>(m_out);

        if (!m_tap->start())
        {
            m_tap.reset();
            return LocalInput::Cannot;
        }

        CGAssociateMouseAndMouseCursorPosition(false);
    }

    m_tap->state.set(true);
    return m_tap->state.on() ? LocalInput::Held : LocalInput::Free;
}

} // namespace updraft::desk
