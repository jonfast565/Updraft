#pragma once
#include "updraft/desk/Types.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::desk {

// One user's desktop: the only way Updraft sees a screen or sends input, live or from a macro. Each platform has a
// backend (Backends::make). All calls may come from any thread; each backend locks what it needs.
class UPDRAFT_DESK_EXPORT Desktop {
public:
    using FrameSink = std::function<void(Frame)>;             // called on the backend's thread
    using PointerSink = std::function<void(Pointer)>;         // the same
    using EndedFn = std::function<void(std::string reason)>;  // the system ended the sharing itself

    virtual ~Desktop() = default;
    virtual std::string backend() const = 0;                  // "macos", "windows", "x11", "wayland", "test"
    virtual Permissions permissions() = 0;                    // never prompts
    virtual SessionState sessionState() = 0;

    // Gets ready for `scope` after the person allowed it here, and may let the system ask them too (macOS privacy
    // settings, a Wayland portal), so it can take minutes. False with a reason when it is not allowed.
    virtual bool open(Scope scope, std::string *err) = 0;
    // Why open() said no, as a session ends with it: "no-permission", "declined" (the system's own question), "no-interaction" (to control), "capture".
    virtual std::string refusal() const { return "no-permission"; }
    virtual void interrupt() {}                               // makes a waiting open() return
    virtual void close() = 0;                                 // stops capture, releases input, ends the system's session

    virtual std::vector<Display> displays() = 0;              // after open()
    virtual bool startCapture(int display, int maxFps, FrameSink sink, std::string *err) = 0;
    virtual void stopCapture() = 0;                           // no sink call begins after it returns

    // Before startCapture(): from then on the pictures come without the pointer, and `sink` hears of each change of it. An empty sink: it is
    // in the pictures again. False where this desktop can't, and then it stays in them.
    virtual bool pointerApart(PointerSink) { return false; }

    // False with a reason when the system refused it; nothing else is typed in its place.
    virtual bool inject(const InputEvent &e, std::string *err) = 0;
    // Every key and button this object holds down. What the system does not let go of now is tried again when
    // sessionState() is Active once more, also after close().
    virtual void releaseAll() = 0;

    // When the person last used their own mouse or keyboard; the epoch when unknown (Permissions::localInput).
    virtual Clock::time_point lastLocalInput() { return {}; }
    // While somebody else controls it: what the person does with their own mouse and keyboard goes nowhere, until `false` or close(). `true` has
    // to come again every few hundred milliseconds (LocalHold::kLapse), and whatever holds must be gone with this process. Three presses of
    // Escape there give everything back at once and end the session through onEnded ("ended-here"); a backend that can't see them must not
    // hold. Free: not yet, as a key is still down.
    virtual LocalInput holdLocal(bool) { return LocalInput::Cannot; }
    virtual void onEnded(EndedFn) {}
};

// Remembers what is held down, so every backend releases it the same way.
class UPDRAFT_DESK_EXPORT HeldInput {
public:
    void note(const InputEvent &e);
    std::vector<InputEvent> takeReleases();   // key and button releases, the last pressed first
    // Releases each through `send`, the last pressed first. One the system did not take stays held, for the next try.
    void release(const std::function<bool(const InputEvent &)> &send);
    bool empty() const { return m_held.empty(); }

private:
    std::vector<InputEvent> m_held;
};

// A desktop that cannot be used here, and why.
class UPDRAFT_DESK_EXPORT UnsupportedDesktop final : public Desktop {
public:
    explicit UnsupportedDesktop(std::string why) : m_why(std::move(why)) {}
    std::string backend() const override { return "unsupported"; }
    Permissions permissions() override { return {m_why, m_why, false, false}; }
    SessionState sessionState() override { return SessionState::Active; }
    bool open(Scope, std::string *err) override { return fail(err); }
    void close() override {}
    std::vector<Display> displays() override { return {}; }
    bool startCapture(int, int, FrameSink, std::string *err) override { return fail(err); }
    void stopCapture() override {}
    bool inject(const InputEvent &, std::string *err) override { return fail(err); }
    void releaseAll() override {}

private:
    bool fail(std::string *err) const { if (err) *err = m_why; return false; }
    std::string m_why;
};

class UPDRAFT_DESK_EXPORT Backends {
public:
    // The backend for the session this process runs in, or an UnsupportedDesktop. Making it captures nothing and asks
    // for nothing.
    static std::unique_ptr<Desktop> make(const std::string &stateDir);
    // For the agent's own helper, which runs with the system's rights: whatever is on this machine's screen, the sign-in screen, the lock
    // screen and the system's prompts as well.
    static std::unique_ptr<Desktop> unattended();
};

} // namespace updraft::desk
