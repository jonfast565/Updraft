// +--------------------------------------------------------------------------------------------------+
// | File:        MacDesktop.h                                                                        |
// | Description: On a Mac, captures the screen and puts in the remote person's input.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MacHold.h"
#include "MacPointer.h"
#include "UpdraftStreamOutput.h"
#include "updraft/desk/Desktop.h"
#include "updraft/desk/HeldInput.h"

#include <atomic>
#include <mutex>
#include <AppKit/AppKit.h>
#include <ApplicationServices/ApplicationServices.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <ScreenCaptureKit/ScreenCaptureKit.h>

namespace updraft::desk
{

class MacDesktop final : public updraft::desk::Desktop
{
    static constexpr int kLongestSide = 2560; // larger (Retina) screens are scaled by the system, on the GPU

public:
    explicit MacDesktop(bool unattended = false)
        : m_unattended(unattended)
    {}

    ~MacDesktop() override { close(); }

    std::string backend() const override { return "macos"; }

    // Only looks: neither call shows a prompt.
    Permissions permissions() override;

    SessionState sessionState() override;

    // The person has said yes here; if macOS has not been told yet, it now asks them itself.
    bool open(Scope scope, std::string* err) override;

    std::string controlRefusal() const override { return m_noInput ? "no-permission" : ""; }

    void close() override;

    std::vector<Display> displays() override;

    bool startCapture(int display, int maxFps, FrameSink sink, std::string* err) override;

    bool pointerApart(PointerSink sink) override
    {
        m_pointerSink = std::move(sink);
        return m_pointerSink != nullptr;
    }

    void stopCapture() override;

    bool inject(const InputEvent& e, std::string* err) override;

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
        const auto before =
            m_heldSince.load() == updraft::desk::Clock::time_point{} ? lastLocalInput() : m_heldSince.load();
        const LocalInput now = m_hold.hold(on);

        m_heldSince = now == LocalInput::Held ? before : updraft::desk::Clock::time_point{};
        return now;
    }

    updraft::desk::Clock::time_point lastLocalInput() override;

    void onEnded(EndedFn f) override
    {
        const std::lock_guard lock(m_endedLock);

        m_ended = std::move(f);
    }

private:
    // A display that sleeps has nothing to capture: it is woken, and stays on until close().
    void wake();

    IOPMAssertionID m_awake = kIOPMNullAssertionID;

    // Once macOS was asked, Updraft is in its lists, and whoever owns this Mac has a switch to turn on there. Nobody
    // waits for that here.
    void list(const Permissions& p);

    std::atomic<bool> m_listed{ false };

    static constexpr const char* kScreen =
        "allow Updraft in System Settings, Privacy & Security, Screen & System Audio Recording";
    static constexpr const char* kInput =
        "allow Updraft in System Settings, Privacy & Security, Accessibility (macOS 27: Device Control and Data Access)";

    static std::vector<CGDirectDisplayID> ids();

    API_AVAILABLE(macos(12.3))

    bool begin(CGDirectDisplayID id, const Display& d, int maxFps, FrameSink sink, std::string* err);

    API_AVAILABLE(macos(12.3)) static SCDisplay* shareable(CGDirectDisplayID id);

    void ended(const std::string& reason);

    // input; m_inputLock is held

    bool post(const InputEvent& e);

    bool send(CGEventRef event);

    bool move(const InputEvent& e);

    // Apps count a double click from the event itself, so clicks close in time and place are numbered here.
    bool button(const InputEvent& e);

    bool key(const InputEvent& e);

    static CGEventFlags flagFor(std::uint16_t usage);

    bool text(const std::string& utf8);

    const bool m_unattended;
    std::mutex m_streamLock;
    std::mutex m_inputLock;
    std::mutex m_endedLock;
    SCStream* m_stream = nil;
    UpdraftStreamOutput* m_output = nil;
    EndedFn m_ended;
    PointerSink m_pointerSink; // the session's thread, like the next
    std::unique_ptr<MacPointer> m_pointer;
    std::atomic<bool> m_open{ false };
    std::atomic<bool> m_noInput{ false }; // of the last open()
    MacHold m_hold
    {
        [this]
        {
            ended("ended-here");
        }
    };
    std::atomic<updraft::desk::Clock::time_point> m_heldSince
    {
        updraft::desk::Clock::time_point{}
    };
    CGEventSourceRef m_source = nullptr;
    HeldInput m_held;
    CGEventFlags m_flags = 0;
    CGPoint m_at{ 0, 0 };
    CGPoint m_clickAt{ -100, -100 };
    CGMouseButton m_lastButton = kCGMouseButtonLeft;
    unsigned m_buttons = 0;
    int m_clicks = 0;
    updraft::desk::Clock::time_point m_clicked{};
};

} // namespace updraft::desk
