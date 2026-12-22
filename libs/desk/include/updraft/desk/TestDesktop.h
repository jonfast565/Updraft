#pragma once
#include "updraft/desk/Desktop.h"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace updraft::desk {

// A made-up desktop for tests and measurements: it draws a moving pattern and writes down the input it is given. It
// touches no real screen, mouse or keyboard.
class UPDRAFT_DESK_EXPORT TestDesktop final : public Desktop {
public:
    struct Options {
        int width = 1920, height = 1080, displays = 1;
        int fps = 60;
        bool moving = true;        // false: one picture, then an idle screen
    };
    struct Injected { InputEvent event; Clock::time_point at; };

    TestDesktop();
    explicit TestDesktop(Options o);
    ~TestDesktop() override;

    std::string backend() const override { return "test"; }
    Permissions permissions() override;
    SessionState sessionState() override { return m_session; }
    bool open(Scope scope, std::string *err) override;
    void close() override;
    std::vector<Display> displays() override;
    bool startCapture(int display, int maxFps, FrameSink sink, std::string *err) override;
    void stopCapture() override;
    bool inject(const InputEvent &e, std::string *err) override;
    void releaseAll() override;
    Clock::time_point lastLocalInput() override { return m_localInput; }
    void onEnded(EndedFn f) override;

    // for tests
    void setPermissions(Permissions p);
    void setSession(SessionState s) { m_session = s; }
    void useLocally() { m_localInput = Clock::now(); }          // the person moved their own mouse
    void refuseInput(bool refuse) { m_refuse = refuse; }
    void refuseReleases(bool refuse) { m_keepsKeys = refuse; }  // as Windows does while UAC's prompt is up
    void endFromSystem(const std::string &reason);              // as a portal closing its session does
    std::vector<Injected> injected() const;
    bool holdsNothing() const;
    bool capturing() const { return m_capturing; }
    bool isOpen() const { return m_open; }
    static std::shared_ptr<Picture> pattern(int width, int height, int frame, int display);
    static std::vector<Rect> changed(int width, int height, int frame);   // between frame - 1 and frame

private:
    void draw(int display, int fps, FrameSink sink);
    Options m_opt;
    mutable std::mutex m_lock;
    Permissions m_permissions;
    std::vector<Injected> m_injected;
    HeldInput m_held;
    EndedFn m_ended;
    std::thread m_thread;
    std::atomic<bool> m_capturing{false}, m_open{false}, m_refuse{false}, m_keepsKeys{false};
    std::atomic<SessionState> m_session{SessionState::Active};
    std::atomic<Clock::time_point> m_localInput{Clock::time_point{}};
};

} // namespace updraft::desk
