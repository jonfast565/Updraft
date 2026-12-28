#include "WinDesktopLocalEvents.h"

#include "Com.h"
#include "InputDesktop.h"
#include "updraft/desk/LocalHold.h"
#include "updraft/desk/LocalInput.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wtsapi32.h>
#include <cmath>
#include <cstring>
#include <future>
#include <thread>

namespace updraft::desk
{

void WinDesktopLocalEvents::start()
{
    if (m_thread.joinable())
    {
        return;
    }

    std::promise<DWORD> ready;
    auto id = ready.get_future();

    auto work = [this, r = std::move(ready)]() mutable
    {
        run(std::move(r));
    };

    m_thread = std::thread(std::move(work));
    m_id = id.get();
}

void WinDesktopLocalEvents::stop()
{
    if (!m_thread.joinable())
    {
        return;
    }

    PostThreadMessageW(m_id, WM_QUIT, 0, 0);
    m_thread.join();
    s_hold.set(false);
}

desk::LocalInput WinDesktopLocalEvents::hold(bool on)
{
    if (!m_thread.joinable())
    {
        return on ? desk::LocalInput::Cannot : desk::LocalInput::Free;
    }

    if (on && m_everywhere)
    {
        PostThreadMessageW(m_id, kFollow, 0, 0); // hooks belong to a desktop, and another may be at the screen now
    }

    if (on && !m_hooked)
    {
        s_hold.set(false);
        return desk::LocalInput::Cannot;
    }

    s_hold.set(on);
    return s_hold.on() ? desk::LocalInput::Held : desk::LocalInput::Free;
}

void WinDesktopLocalEvents::run(std::promise<DWORD> ready)
{
    MSG message;

    PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE); // makes the thread's message queue before anyone posts to it
    s_thread = GetCurrentThreadId();

    if (m_everywhere)
    {
        InputDesktop::follow();
    }

    hook();
    ready.set_value(GetCurrentThreadId());

    while (GetMessageW(&message, nullptr, 0, 0) > 0)
    {
        if (message.message == kOut)
        {
            m_out(); // not from within the hook, which has to answer at once
        }
        else if (message.message == kFollow)
        {
            follow();
        }
        else
        {
            DispatchMessageW(&message);
        }
    }

    unhook();
}

void WinDesktopLocalEvents::unhook()
{
    m_hooked = false;

    if (m_mouse)
    {
        UnhookWindowsHookEx(m_mouse);
    }

    if (m_keys)
    {
        UnhookWindowsHookEx(m_keys);
    }

    m_mouse = m_keys = nullptr;
}

void WinDesktopLocalEvents::follow()
{
    if (InputDesktop::followed())
    {
        return;
    }

    unhook();
    InputDesktop::follow();
    hook();
}

LRESULT WinDesktopLocalEvents::answer(LocalHold::Answer a, int code, WPARAM w, LPARAM l)
{
    if (a == LocalHold::Answer::Out)
    {
        PostThreadMessageW(s_thread, kOut, 0, 0);
    }

    if (a != LocalHold::Answer::Passes)
    {
        return 1;
    }

    s_last = Clock::now();
    return CallNextHookEx(nullptr, code, w, l);
}

LocalHold::Answer WinDesktopLocalEvents::button(WPARAM w, DWORD data)
{
    switch (w)
    {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
        return s_hold.button(1, w == WM_LBUTTONDOWN);
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
        return s_hold.button(2, w == WM_RBUTTONDOWN);
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
        return s_hold.button(3, w == WM_MBUTTONDOWN);
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
        return s_hold.button(3 + HIWORD(data), w == WM_XBUTTONDOWN);
    default:
        return s_hold.other();
    }
}

} // namespace updraft::desk
