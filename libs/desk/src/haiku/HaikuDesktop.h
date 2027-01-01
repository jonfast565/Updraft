// +--------------------------------------------------------------------------------------------------+
// | File:        HaikuDesktop.h                                                                      |
// | Description: Haiku: captures the screen and puts in the remote person's keyboard and mouse       |
// |              input.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "InputPost.h"
#include "updraft/desk/Desktop.h"
#include "updraft/desk/HeldInput.h"
#include "updraft/base/ThreadHandle.h"

#include <Application.h>
#include <Bitmap.h>
#include <File.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <Roster.h>
#include <Screen.h>
#include <View.h>
#include <atomic>
#include <cstring>
#include <mutex>

namespace updraft::desk
{

class HaikuDesktop final : public Desktop
{
public:
    ~HaikuDesktop() override { close(); }

    std::string backend() const override { return "haiku"; }

    Permissions permissions() override { return {}; }

    // The screen saver is also what asks for the password; without one set, it only covers the screen.
    SessionState sessionState() override;

    bool open(Scope scope, std::string* err) override;

    std::string controlRefusal() const override { return m_noInput ? "control-unsupported" : ""; }

    void close() override
    {
        stopCapture();
        releaseAll();
        m_open = false;
    }

    std::vector<Display> displays() override;

    bool startCapture(int display, int maxFps, FrameSink sink, std::string* err) override;

    void stopCapture() override;

    bool inject(const InputEvent& e, std::string* err) override;

    void releaseAll() override;

    void onEnded(EndedFn f) override { m_ended = std::move(f); }

private:
    // False when the screen changed its size or can't be read any more.
    bool grab(int fps, const FrameSink& sink);

    static bool post(const InputEvent& e, InputPost* p);

    bool send(const InputEvent& e);

    // One character at a time: the first byte says how many it has.
    static bool type(const std::string& text);

    std::mutex m_lock;
    HeldInput m_held;
    std::atomic<bool> m_open{ false };
    std::atomic<bool> m_noInput{ false }; // of the last open()
    std::atomic<bool> m_capturing{ false };
    base::ThreadHandle m_thread;
    EndedFn m_ended;
};

} // namespace updraft::desk
