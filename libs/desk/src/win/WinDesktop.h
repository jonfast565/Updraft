// +--------------------------------------------------------------------------------------------------+
// | File:        WinDesktop.h                                                                        |
// | Description: Windows: captures the screen and puts in input, for one person's session or for     |
// |              whatever is on the screen.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../PointerTeller.h"
#include "WinDesktopLocalEvents.h"
#include "updraft/desk/Desktop.h"
#include "updraft/desk/HeldInput.h"
#include "updraft/desk/TypingPace.h"

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wtsapi32.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <optional>
#include <thread>

namespace updraft::desk
{

class Duplication;

class WinDesktop final : public Desktop
{
public:
    explicit WinDesktop(bool everywhere = false)
        : m_everywhere(everywhere),
          m_local(everywhere,
                  [this]
                  {
                      ended("ended-here");
                  })
    {}

    ~WinDesktop() override { close(); }

    std::string backend() const override { return m_everywhere ? "windows-system" : "windows"; }

    Permissions permissions() override
    {
        return { {}, {}, true, true };
    } // Windows asks nobody: our own consent is the only gate

    SessionState sessionState() override;

    bool open(Scope scope, std::string* err) override;

    void close() override
    {
        stopCapture();
        m_wanted = false;
        releaseAll();
        m_local.stop();
        m_open = false;
    }

    std::vector<Display> displays() override;

    bool startCapture(int display, int maxFps, FrameSink sink, std::string* err) override;

    bool pointerApart(PointerSink sink) override
    {
        m_pointerSink = std::move(sink);
        return m_pointerSink != nullptr;
    }

    void stopCapture() override
    {
        m_capturing = false;

        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    bool inject(const InputEvent& e, std::string* err) override;

    // Input goes to the desktop in front: while UAC's prompt or the lock screen is, a release would be lost there.
    void releaseAll() override;

    // Asked for a few times a second in a session and every few seconds otherwise: what is still held goes now.
    SessionState releaseLeftovers(SessionState s)
    {
        if (s == SessionState::Active && !m_wanted)
        {
            releaseAll();
        }

        return s;
    }

    Clock::time_point lastLocalInput() override { return WinDesktopLocalEvents::last(); }

    desk::LocalInput holdLocal(bool on) override { return m_local.hold(on); }

    void onEnded(EndedFn f) override
    {
        const std::lock_guard lock(m_lock);

        m_ended = std::move(f);
    }

private:
    // A display that Windows switched off gives no pictures, and only input brings it back.
    void wake() const;

    // UAC's prompt and the lock screen are on desktops an ordinary program may not even open.
    static bool ordinaryDesktop();

    // For the helper: this session may have nobody signed in, and is of no use once another is at the screen.
    static SessionState everywhere(WTS_CONNECTSTATE_CLASS state, LONG flags);

    void capture(int display, int maxFps, const FrameSink& sink, PointerTeller& apart);

    // At the start, after a mode change, and while UAC's prompt is up. False: `dup` is empty.
    bool duplicate(int display, std::optional<Duplication>* dup) const;

    void ended(const std::string& reason);

    static INPUT mouse(DWORD flags, LONG x = 0, LONG y = 0, LONG data = 0);

    static INPUT key(WORD vk, WORD scan, DWORD flags);

    std::vector<INPUT> inputs(const InputEvent& e);

    // Absolute positions are 0..65535 over all monitors together.
    std::vector<INPUT> move(const InputEvent& e);

    static std::vector<INPUT> button(const InputEvent& e);

    // By position (scan code). Pause and Num Lock share one, so those two go by name.
    static std::vector<INPUT> keyPress(const InputEvent& e);

    static std::vector<INPUT> character(char16_t c);

    bool type(const InputEvent& e, std::string* err);
    bool put(const InputEvent& e, std::vector<INPUT> in, std::string* err); // with the lock

    const bool m_everywhere;
    std::mutex m_lock;
    HeldInput m_held;
    TypingPace m_pace;
    std::vector<RECT> m_monitors;
    Clock::time_point m_monitorsAt{};
    EndedFn m_ended;
    PointerSink m_pointerSink; // the session's thread
    WinDesktopLocalEvents m_local;
    std::thread m_thread;
    std::atomic<bool> m_open{ false };
    std::atomic<bool> m_capturing{ false };
    std::atomic<bool> m_wanted{ false }; // keys may be held on purpose; when not, any that are must be let go
};

} // namespace updraft::desk
