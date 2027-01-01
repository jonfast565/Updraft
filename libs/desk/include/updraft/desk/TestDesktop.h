// +--------------------------------------------------------------------------------------------------+
// | File:        TestDesktop.h                                                                       |
// | Description: A made-up desktop for tests and measurements: it draws a moving pattern and writes  |
// |              down the input it is given.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"
#include "updraft/desk/Desktop.h"
#include "updraft/desk/HeldInput.h"
#include "updraft/desk/LocalHold.h"
#include "updraft/desk/Picture.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace updraft::desk
{

class Page;

// A made-up desktop for tests and measurements: it draws a moving pattern and writes down the input it is given. It
// touches no real screen, mouse or keyboard.
class UPDRAFT_DESK_EXPORT TestDesktop final : public Desktop
{
public:
    // What happens on it. The pattern moves everywhere at once; the others are what people do.
    enum class Scene
    {
        Pattern,
        Still,
        Typing,
        Scrolling,
        Windows
    };

    struct Options
    {
        int width = 1920;
        int height = 1080;
        int displays = 1;
        int fps = 60;
        bool moving = true; // false: one picture, then an idle screen
        Scene scene = Scene::Pattern;
        bool pointer = false; // it has a mouse pointer, which goes where input puts it (not with the pattern)
    };

    struct Injected
    {
        InputEvent event;
        Clock::time_point at;
    };

    TestDesktop();
    explicit TestDesktop(Options o);
    ~TestDesktop() override;

    std::string backend() const override { return "test"; }

    Permissions permissions() override;

    SessionState sessionState() override { return m_session; }

    bool open(Scope scope, std::string* err) override;

    std::string controlRefusal() const override { return m_inputRefused ? "no-permission" : ""; }

    void close() override;
    std::vector<Display> displays() override;
    bool startCapture(int display, int maxFps, FrameSink sink, std::string* err) override;
    void stopCapture() override;
    bool pointerApart(PointerSink sink) override;
    bool inject(const InputEvent& e, std::string* err) override;
    void releaseAll() override;

    Clock::time_point lastLocalInput() override { return m_localInput; }

    LocalInput holdLocal(bool on) override;
    void onEnded(EndedFn f) override;

    // for tests
    void setPermissions(Permissions p);

    void setSession(SessionState s) { m_session = s; }

    void movePointer(double x, double y, bool visible = true); // as the person there does it
    bool useLocally();                                 // the person moved their own mouse; false: it went nowhere
    bool pressLocally(std::uint16_t usage, bool down); // the same, of their keyboard

    void cannotHold() { m_canHold = false; }

    void refuseInput(bool refuse) { m_refuse = refuse; }

    void refuseReleases(bool refuse) { m_keepsKeys = refuse; } // as Windows does while UAC's prompt is up

    void endFromSystem(const std::string& reason); // as a portal closing its session does
    std::vector<Injected> injected() const;
    bool holdsNothing() const;

    bool capturing() const { return m_capturing; }

    bool isOpen() const { return m_open; }

    static std::shared_ptr<Picture> pattern(int width, int height, int frame, int display);
    static std::vector<Rect> changed(int width, int height, int frame); // between frame - 1 and frame

private:
    void draw(int display, int fps, FrameSink sink);
    void perform(int fps, const FrameSink& sink); // a scene, with the pointer
    // What people do at the frame `n` of a scene; gives what that changed.
    std::vector<Rect> act(Page* page, std::int64_t n, int fps) const;
    Rect pointerPlace(int width, int height); // empty: there is none to see
    static void drawGround(Picture* onto, int display);
    static void writeLine(Picture* onto, const Rect& line, std::uint32_t seed);
    static void writeLetter(Picture* onto, int x, int y, std::uint32_t seed);

    Options m_opt;
    mutable std::mutex m_lock;
    Permissions m_permissions;
    std::vector<Injected> m_injected;
    HeldInput m_held;
    LocalHold m_hold;
    EndedFn m_ended;
    PointerSink m_pointerSink; // set: the pointer is not in the pictures
    Pointer m_pointer
    {
        true,
        0.5,
        0.5,
        nullptr
    };
    base::ThreadHandle m_thread;
    std::atomic<bool> m_capturing{ false };
    std::atomic<bool> m_open{ false };
    std::atomic<bool> m_inputRefused{ false };
    std::atomic<bool> m_refuse{ false };
    std::atomic<bool> m_keepsKeys{ false };
    std::atomic<bool> m_canHold{ true };
    std::atomic<SessionState> m_session{ SessionState::Active };
    std::atomic<Clock::time_point> m_localInput
    {
        Clock::time_point{}
    };
};

} // namespace updraft::desk
