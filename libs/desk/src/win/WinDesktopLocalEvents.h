// +--------------------------------------------------------------------------------------------------+
// | File:        WinDesktopLocalEvents.h                                                             |
// | Description: Tells the person's own mouse and keyboard from what SendInput made: Windows marks   |
// |              the latter.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/LocalHold.h"
#include "updraft/desk/LocalInput.h"
#include "updraft/base/ThreadHandle.h"

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wtsapi32.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include <future>
#include <functional>

namespace updraft::desk
{

// Tells the person's own mouse and keyboard from what SendInput made: Windows marks the latter. Only that mark is
// noted, never which key it was. While LocalHold says so, nothing of theirs goes on from here. Runs while the desktop
// is open for control; the hooks are gone with this process, and Windows drops them itself when they don't answer in
// time.
class WinDesktopLocalEvents
{
public:
    using OutFn = std::function<void()>;

    WinDesktopLocalEvents(bool everywhere, OutFn out)
        : m_everywhere(everywhere),
          m_out(std::move(out))
    {}

    ~WinDesktopLocalEvents() { stop(); }

    void start();

    void stop();

    desk::LocalInput hold(bool on);

    static Clock::time_point last() { return s_last.load(); }

private:
    void run(std::promise<DWORD> ready);

    void hook()
    {
        const HINSTANCE self = GetModuleHandleW(nullptr);

        m_mouse = SetWindowsHookExW(WH_MOUSE_LL, &onMouse, self, 0);
        m_keys = SetWindowsHookExW(WH_KEYBOARD_LL, &onKey, self, 0);
        m_hooked = m_mouse && m_keys;
    }

    void unhook();

    // A thread with hooks can't change its desktop.
    void follow();

    static LRESULT answer(LocalHold::Answer a, int code, WPARAM w, LPARAM l);

    static LocalHold::Answer button(WPARAM w, DWORD data);

    static LRESULT CALLBACK onMouse(int code, WPARAM w, LPARAM l)
    {
        const auto& m = *reinterpret_cast<const MSLLHOOKSTRUCT*>(l);

        if (code != HC_ACTION || (m.flags & LLMHF_INJECTED))
        {
            return CallNextHookEx(nullptr, code, w, l);
        }

        return answer(button(w, m.mouseData), code, w, l);
    }

    static LRESULT CALLBACK onKey(int code, WPARAM w, LPARAM l)
    {
        const auto& k = *reinterpret_cast<const KBDLLHOOKSTRUCT*>(l);

        if (code != HC_ACTION || (k.flags & LLKHF_INJECTED))
        {
            return CallNextHookEx(nullptr, code, w, l);
        }

        const DWORD which = k.scanCode | (k.flags & LLKHF_EXTENDED ? 0x100u : 0u);

        return answer(s_hold.key(which, k.vkCode == VK_ESCAPE, !(k.flags & LLKHF_UP)), code, w, l);
    }

    static constexpr UINT kOut = WM_APP + 1;
    static constexpr UINT kFollow = WM_APP + 2;
    static inline std::atomic<Clock::time_point> s_last
    {
        Clock::time_point{}
    };
    static inline LocalHold s_hold; // a hook gets nothing of ours handed over, and one desktop is open at a time
    static inline std::atomic<DWORD> s_thread{ 0 };
    const bool m_everywhere;
    const OutFn m_out;
    // the thread's
    HHOOK m_mouse = nullptr;
    HHOOK m_keys = nullptr;
    std::atomic<bool> m_hooked{ false };
    base::ThreadHandle m_thread;
    DWORD m_id = 0;
};

} // namespace updraft::desk
