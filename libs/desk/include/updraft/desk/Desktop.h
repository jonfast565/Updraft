// +--------------------------------------------------------------------------------------------------+
// | File:        Desktop.h                                                                           |
// | Description: One user's desktop: the only way Updraft sees a screen or sends input, live or from |
// |              a macro.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Display.h"
#include "updraft/desk/Frame.h"
#include "updraft/desk/InputEvent.h"
#include "updraft/desk/LocalInput.h"
#include "updraft/desk/Permissions.h"
#include "updraft/desk/Pointer.h"
#include "updraft/desk/SessionState.h"

#include <functional>
#include <string>
#include <vector>

namespace updraft::desk
{

// One user's desktop: the only way Updraft sees a screen or sends input, live or from a macro. Each platform has a
// backend (Backends::make). All calls may come from any thread; each backend locks what it needs.
class UPDRAFT_DESK_EXPORT Desktop
{
public:
    using FrameSink = std::function<void(Frame)>;            // called on the backend's thread
    using PointerSink = std::function<void(Pointer)>;        // the same
    using EndedFn = std::function<void(std::string reason)>; // the system ended the sharing itself

    virtual ~Desktop() = default;
    virtual std::string backend() const = 0; // "macos", "windows", "x11", "wayland", "test"
    virtual Permissions permissions() = 0;   // never prompts
    virtual SessionState sessionState() = 0;

    // Gets ready for `scope` after the person allowed it here, and may let the system ask them too (macOS privacy
    // settings, a Wayland portal), so it can take minutes. False with a reason when the screen may not be seen. Where
    // it may be seen but not controlled, it opens all the same, and controlRefusal() says why.
    virtual bool open(Scope scope, std::string* err) = 0;

    // Why open() said no, as a session ends with it: "no-permission", "declined" (the system's own question),
    // "capture".
    virtual std::string refusal() const { return "no-permission"; }

    // After open(Control): why there is no input all the same, as the viewer is told: "no-permission",
    // "no-interaction",
    // "control-unsupported"; "" = it can be controlled.
    virtual std::string controlRefusal() const { return {}; }

    virtual void interrupt() {} // makes a waiting open() return

    virtual void close() = 0; // stops capture, releases input, ends the system's session

    virtual std::vector<Display> displays() = 0; // after open()
    virtual bool startCapture(int display, int maxFps, FrameSink sink, std::string* err) = 0;
    virtual void stopCapture() = 0; // no sink call begins after it returns

    // Before startCapture(): from then on the pictures come without the pointer, and `sink` hears of each change of it.
    // An empty sink: it is in the pictures again. False where this desktop can't, and then it stays in them.
    virtual bool pointerApart(PointerSink) { return false; }

    // False with a reason when the system refused it; nothing else is typed in its place.
    virtual bool inject(const InputEvent& e, std::string* err) = 0;
    // Every key and button this object holds down. What the system does not let go of now is tried again when
    // sessionState() is Active once more, also after close().
    virtual void releaseAll() = 0;

    // When the person last used their own mouse or keyboard; the epoch when unknown (Permissions::localInput).
    virtual Clock::time_point lastLocalInput() { return {}; }

    // While somebody else controls it: what the person does with their own mouse and keyboard goes nowhere, until
    // `false` or close(). `true` has to come again every few hundred milliseconds (LocalHold::kLapse), and whatever
    // holds must be gone with this process. Three presses of Escape there give everything back at once and end the
    // session through onEnded ("ended-here"); a backend that can't see them must not hold. Free: not yet, as a key is
    // still down.
    virtual LocalInput holdLocal(bool) { return LocalInput::Cannot; }

    virtual void onEnded(EndedFn) {}
};

} // namespace updraft::desk
