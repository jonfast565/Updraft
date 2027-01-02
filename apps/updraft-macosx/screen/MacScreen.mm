#include "MacScreen.h"

#include "../src/SteadyTime.h"
#import "ShareBanner.h"
#import "ShareQuestion.h"
#include "SystemCall.h"

#include <CoreServices/CoreServices.h>

#include <algorithm>

namespace updraft::macosx
{

MacScreen::MacScreen()
    : m_source(ScreenSource::here()),
      m_banner([[ShareBanner alloc] init])
{}

MacScreen::~MacScreen()
{
    hide();
    [m_banner release];
}

std::string MacScreen::session()
{
    const CFDictionaryRef now = CGSessionCopyCurrentDictionary();

    if (!now)
    {
        return "no-user";
    }

    const auto is = [now](CFStringRef name)
    {
        const CFTypeRef value = CFDictionaryGetValue(now, name);

        return value && CFGetTypeID(value) == CFBooleanGetTypeID() && CFBooleanGetValue(CFBooleanRef(value));
    };

    const bool here = is(kCGSessionOnConsoleKey);
    const bool locked = is(CFSTR("CGSSessionScreenIsLocked"));

    CFRelease(now);
    return locked ? "locked" : here ? "" : "no-user";
}

bool MacScreen::seen()
{
    using Asks = bool();
    const auto may = SystemCall::find<Asks>("CGPreflightScreenCaptureAccess");
    const auto request = SystemCall::find<Asks>("CGRequestScreenCaptureAccess");

    // the request puts this program into the list where a person allows it
    return !may || may() || (request && request());
}

std::string MacScreen::problem(bool control)
{
    if (const std::string why = session(); !why.empty())
    {
        return why;
    }

    int width = 0;
    int height = 0;
    if (!seen() || !m_source->size(&width, &height))
    {
        return "view-unsupported";
    }

    return control && !MacInput::allowed() ? "control-unsupported" : "";
}

legacy::Screen::Answer MacScreen::ask(const Question& question)
{
    return [ShareQuestion ask:question];
}

void MacScreen::show(const Banner& banner)
{
    [m_banner show:banner];
}

void MacScreen::hide()
{
    m_input.release();
    [m_banner hide];
}

bool MacScreen::ended()
{
    return [m_banner ended];
}

// A screen that sleeps, or its saver, is no picture.
void MacScreen::stayAwake()
{
    const std::uint64_t now = milliseconds();
    if (m_awake == 0 || now - m_awake > kAwake)
    {
        m_awake = now;
        UpdateSystemActivity(OverallAct);
    }
}

void MacScreen::idle(int ms)
{
    const std::uint64_t until = milliseconds() + std::uint64_t(std::max(ms, 0));
    for (;;)
    {
        NSAutoreleasePool* pool = [[NSAutoreleasePool alloc] init];
        const std::uint64_t now = milliseconds();
        NSDate* limit =
            now < until ? [NSDate dateWithTimeIntervalSinceNow:double(until - now) / 1000] : [NSDate distantPast];
        NSEvent* event = [NSApp nextEventMatchingMask:NSAnyEventMask
                                            untilDate:limit
                                               inMode:NSDefaultRunLoopMode
                                              dequeue:YES];

        if (event)
        {
            [NSApp sendEvent:event];
        }

        [pool release];

        if (!event && milliseconds() >= until)
        {
            break;
        }
    }

    stayAwake();
}

std::uint64_t MacScreen::milliseconds() const
{
    return SteadyTime::milliseconds();
}

legacy::Screen::Shape MacScreen::shape()
{
    Shape now;

    now.layout = Layout::Xrgb32;

    if (!session().empty() || !m_source->size(&now.width, &now.height))
    {
        now.width = now.height = 0;
    }

    return now;
}

const std::uint8_t* MacScreen::rows(int from, int count, int* stride)
{
    int width = 0;

    int height = 0;
    if (!m_source->size(&width, &height) || from < 0 || count < 1 || from + count > height)
    {
        return nullptr;
    }

    *stride = width * 4;

    m_rows.resize(std::size_t(*stride) * std::size_t(count));

    if (!m_source->rows(from, count, m_rows.data()))
    {
        return nullptr;
    }

    m_pointer.look(milliseconds());
    m_pointer.draw(m_rows.data(), width, from, count);
    return m_rows.data();
}

bool MacScreen::inject(const desk::InputEvent& event)
{
    return m_input.inject(event);
}

} // namespace updraft::macosx
