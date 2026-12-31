// Windows: Desktop Duplication for the screen, SendInput for the mouse and keyboard. The UAC prompt, the login window
// and a locked screen are on other desktops. In a person's own session this neither captures nor controls them; for the
// agent's helper, which runs as the system, it follows whichever is on the screen (InputDesktop).
#include "WinDesktop.h"

#include "Com.h"
#include "Duplication.h"
#include "InputDesktop.h"
#include "Output.h"
#include "PointerTeller.h"
#include "updraft/base/Text.h"
#include "updraft/desk/KeyMap.h"
#include "updraft/desk/LocalHold.h"
#include "updraft/desk/PointerPack.h"
#include "updraft/desk/WheelNotches.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wtsapi32.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <optional>
#include <thread>

namespace updraft::desk
{

SessionState WinDesktop::sessionState()
{
    WTSINFOEXW* info = nullptr;

    DWORD size = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfoEx,
                                     reinterpret_cast<LPWSTR*>(&info), &size) ||
        !info)
    {
        return SessionState::Unknown;
    }

    const bool known = info->Level == 1;
    const LONG flags = known ? info->Data.WTSInfoExLevel1.SessionFlags : WTS_SESSIONSTATE_UNKNOWN;
    const WTS_CONNECTSTATE_CLASS state = known ? info->Data.WTSInfoExLevel1.SessionState : WTSDown;

    WTSFreeMemory(info);

    if (m_everywhere)
    {
        return everywhere(state, flags);
    }

    if (state != WTSActive)
    {
        return SessionState::NoUser;
    }

    if (flags == WTS_SESSIONSTATE_LOCK)
    {
        return SessionState::Locked;
    }

    if (flags != WTS_SESSIONSTATE_UNLOCK)
    {
        return SessionState::Unknown;
    }

    return releaseLeftovers(ordinaryDesktop() ? SessionState::Active : SessionState::Secure);
}

bool WinDesktop::open(Scope scope, std::string* err)
{
    wake();

    if (Output::all().empty())
    {
        *err = "this session has no screen that can be shared";

        return false;
    }

    if (scope == Scope::Control)
    {
        m_local.start();
    }

    m_open = m_wanted = true;
    return true;
}

std::vector<Display> WinDesktop::displays()
{
    std::vector<Display> out;

    for (const Output& o : Output::all())
    {
        const RECT& rect = o.desc.DesktopCoordinates;

        out.push_back(
            { "Display " + std::to_string(out.size() + 1), o.width(), o.height(), rect.left == 0 && rect.top == 0 });
    }

    return out;
}

bool WinDesktop::startCapture(int display, int maxFps, FrameSink sink, std::string* err)
{
    stopCapture();

    if (!m_open || display < 0 || std::size_t(display) >= Output::all().size())
    {
        *err = "no such display";

        return false;
    }

    m_capturing = true;

    auto work = [this, display, maxFps, sink = std::move(sink), apart = PointerTeller(m_pointerSink)]() mutable
    {
        capture(display, maxFps, sink, apart);
    };

    m_thread = std::thread(std::move(work));
    return true;
}

bool WinDesktop::inject(const InputEvent& e, std::string* err)
{
    if (e.kind == InputEvent::Kind::Text)
    {
        return type(e, err);
    }

    const std::lock_guard lock(m_lock);

    return put(e, inputs(e), err);
}

// One character at a time. It waits without the lock: whoever ends the session meanwhile doesn't wait for the rest.
bool WinDesktop::type(const InputEvent& e, std::string* err)
{
    for (const char16_t c : base::Text::toUtf16(e.text))
    {
        std::unique_lock lock(m_lock);
        const auto due = m_pace.due();

        lock.unlock();
        std::this_thread::sleep_until(due);
        lock.lock();

        if (!put(e, character(c), err))
        {
            return false;
        }

        m_pace.typed(Clock::now());
    }

    return true;
}

bool WinDesktop::put(const InputEvent& e, std::vector<INPUT> in, std::string* err)
{
    if (!m_open)
    {
        *err = "the desktop is not open";

        return false;
    }

    if (in.empty())
    {
        *err = "this key or display does not exist here";

        return false;
    }

    if (m_everywhere)
    {
        InputDesktop::follow();
    }

    if (SendInput(UINT(in.size()), in.data(), sizeof(INPUT)) != in.size())
    {
        *err = "Windows refused the input (a window with administrator rights may be in front)";

        return false;
    }

    m_held.note(e);
    return true;
}

void WinDesktop::releaseAll()
{
    const std::lock_guard lock(m_lock);

    if (m_held.empty() || !(m_everywhere ? InputDesktop::follow() : ordinaryDesktop()))
    {
        return;
    }

    const auto version = [this](const InputEvent& e)
    {
        std::vector<INPUT> in = inputs(e);

        return in.empty() || SendInput(UINT(in.size()), in.data(), sizeof(INPUT)) == in.size();
    };

    m_held.release(version);
}

void WinDesktop::wake() const
{
    if (m_everywhere)
    {
        InputDesktop::follow();
    }

    INPUT nudge[] = { mouse(MOUSEEVENTF_MOVE, 1, 0), mouse(MOUSEEVENTF_MOVE, -1, 0) };

    SendInput(2, nudge, sizeof(INPUT));
}

bool WinDesktop::ordinaryDesktop()
{
    const HDESK inputDesktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);

    if (!inputDesktop)
    {
        return false;
    }

    const std::wstring name = InputDesktop::nameOf(inputDesktop);

    CloseDesktop(inputDesktop);
    return _wcsicmp(name.c_str(), L"Default") == 0;
}

SessionState WinDesktop::everywhere(WTS_CONNECTSTATE_CLASS state, LONG flags)
{
    DWORD mine = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &mine) || mine != WTSGetActiveConsoleSessionId())
    {
        return SessionState::Unknown;
    }

    if (state != WTSActive && state != WTSConnected)
    {
        return SessionState::Unknown;
    }

    LPWSTR name = nullptr;
    DWORD bytes = 0;
    const bool known =
        WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSUserName, &name, &bytes) && name;
    const bool nobody = known && *name == L'\0';

    if (known)
    {
        WTSFreeMemory(name);
    }

    if (nobody)
    {
        return SessionState::NoUser;
    }

    if (flags == WTS_SESSIONSTATE_LOCK)
    {
        return SessionState::Locked;
    }

    return ordinaryDesktop() ? SessionState::Active : SessionState::Secure;
}

void WinDesktop::capture(int display, int maxFps, const FrameSink& sink, PointerTeller& apart)
{
    const auto every = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(0.8 / maxFps));
    std::optional<Duplication> dup;
    auto lostAt = Clock::now();
    auto begunAt = lostAt;
    Clock::time_point last{};
    bool any = false;

    SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED); // until this thread ends

    while (m_capturing)
    {
        if (!dup && duplicate(display, &dup))
        {
            begunAt = Clock::now();
            any = false;
            continue;
        }

        if (!dup && Clock::now() - lostAt > std::chrono::seconds(10) && ordinaryDesktop())
        {
            return ended("capture");
        }

        if (!dup)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            continue;
        }

        Frame frame;
        const auto got = dup->next(&frame, 100, apart);

        lostAt = Clock::now();

        if (got == Duplication::Got::Lost)
        {
            dup.reset();
        }

        // The first picture comes at once, unless it was begun while the display was off: then none ever does.
        if (got == Duplication::Got::Nothing && !any && Clock::now() - begunAt > std::chrono::seconds(1))
        {
            wake();
            dup.reset();
        }

        if (got != Duplication::Got::Picture)
        {
            continue;
        }

        any = true;
        sink(std::move(frame));
        std::this_thread::sleep_until(last + every); // changes meanwhile are gathered into the next picture
        last = Clock::now();
    }
}

bool WinDesktop::duplicate(int display, std::optional<Duplication>* dup) const
{
    if (m_everywhere)
    {
        InputDesktop::follow(); // access is lost when another desktop comes to the screen
    }

    const auto all = Output::all();

    dup->emplace();

    if (std::size_t(display) < all.size() && (*dup)->begin(all[std::size_t(display)]))
    {
        return true;
    }

    dup->reset();
    return false;
}

void WinDesktop::ended(const std::string& reason)
{
    EndedFn f;

    {
        const std::lock_guard lock(m_lock);

        f = m_ended;
    }

    if (f)
    {
        f(reason);
    }
}

INPUT WinDesktop::mouse(DWORD flags, LONG x, LONG y, LONG data)
{
    INPUT i{};
    i.type = INPUT_MOUSE;
    i.mi.dx = x;
    i.mi.dy = y;
    i.mi.mouseData = DWORD(data);
    i.mi.dwFlags = flags;

    return i;
}

INPUT WinDesktop::key(WORD vk, WORD scan, DWORD flags)
{
    INPUT i{};
    i.type = INPUT_KEYBOARD;
    i.ki.wVk = vk;
    i.ki.wScan = scan;
    i.ki.dwFlags = flags;

    return i;
}

std::vector<INPUT> WinDesktop::inputs(const InputEvent& e)
{
    switch (e.kind)
    {
    case InputEvent::Kind::Move:
        return move(e);
    case InputEvent::Kind::Button:
        return button(e);
    case InputEvent::Kind::Scroll:
    {
        std::vector<INPUT> out;

        if (e.dy != 0)
        {
            out.push_back(mouse(MOUSEEVENTF_WHEEL, 0, 0, LONG(std::lround(-WheelNotches::of(e.dy) * WHEEL_DELTA))));
        }

        if (e.dx != 0)
        {
            out.push_back(mouse(MOUSEEVENTF_HWHEEL, 0, 0, LONG(std::lround(WheelNotches::of(e.dx) * WHEEL_DELTA))));
        }

        return out;
    }
    case InputEvent::Kind::Key:
        return keyPress(e);
    case InputEvent::Kind::Text:
        return {}; // one by one, in inject()
    }

    return {};
}

std::vector<INPUT> WinDesktop::move(const InputEvent& e)
{
    const auto now = Clock::now();
    if (now - m_monitorsAt > std::chrono::seconds(1))
    {
        // listing them is too slow for every move
        m_monitors.clear();

        for (const Output& o : Output::all())
        {
            m_monitors.push_back(o.desc.DesktopCoordinates);
        }

        m_monitorsAt = now;
    }

    if (e.display < 0 || std::size_t(e.display) >= m_monitors.size())
    {
        return {};
    }

    const RECT& rect = m_monitors[std::size_t(e.display)];
    const double x = rect.left + e.x * (rect.right - rect.left - 1);
    const double y = rect.top + e.y * (rect.bottom - rect.top - 1);
    const double left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const double top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const double w = std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN));
    const double h = std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN));
    return
    {
        mouse(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK,
              LONG((x - left + 0.5) * 65536 / w), LONG((y - top + 0.5) * 65536 / h))
    };
}

std::vector<INPUT> WinDesktop::button(const InputEvent& e)
{
    switch (e.button)
    {
    case MouseButton::Left:
        return { mouse(e.down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP) };
    case MouseButton::Right:
        return { mouse(e.down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP) };
    case MouseButton::Middle:
        return { mouse(e.down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP) };
    case MouseButton::Back:
        return { mouse(e.down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP, 0, 0, XBUTTON1) };
    case MouseButton::Forward:
        return { mouse(e.down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP, 0, 0, XBUTTON2) };
    }

    return {};
}

std::vector<INPUT> WinDesktop::keyPress(const InputEvent& e)
{
    const auto scan = KeyMap::windowsScan(e.usage);

    if (!scan)
    {
        return {};
    }

    const DWORD up = e.down ? 0 : KEYEVENTF_KEYUP;

    if (*scan == 0x45)
    {
        return { key(VK_PAUSE, 0, up) };
    }

    if (*scan == 0x145)
    {
        return { key(VK_NUMLOCK, 0x45, up | KEYEVENTF_EXTENDEDKEY) };
    }

    return { key(0, WORD(*scan & 0xFF), up | KEYEVENTF_SCANCODE | (*scan & 0x100 ? KEYEVENTF_EXTENDEDKEY : 0)) };
}

std::vector<INPUT> WinDesktop::character(char16_t c)
{
    return { key(0, WORD(c), KEYEVENTF_UNICODE), key(0, WORD(c), KEYEVENTF_UNICODE | KEYEVENTF_KEYUP) };
}

} // namespace updraft::desk
