// Linux on X11: XShm for the screen, with XDamage to know what changed, and XTest for input. X11 asks nobody, so
// Updraft's own consent is the only gate.
#include "X11Desktop.h"

#include "Grabber.h"
#include "LinuxBackends.h"
#include "LinuxSession.h"
#include "X.h"
#include "X11DesktopMonitor.h"
#include "updraft/base/Text.h"
#include "updraft/desk/KeyMap.h"
#include "updraft/desk/LocalHold.h"
#include "updraft/desk/PointerPack.h"

#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/XTest.h>
#include <X11/extensions/Xfixes.h>
#include <X11/keysym.h>
#ifdef UPDRAFT_DESK_XDAMAGE
#include <X11/extensions/Xdamage.h>
#endif
#ifdef UPDRAFT_DESK_XRANDR
#include <X11/extensions/Xrandr.h>
#endif
#ifdef UPDRAFT_DESK_XI
#include <X11/extensions/XInput.h>
#include <X11/extensions/XInput2.h>
#endif
#include <sys/ipc.h>
#include <sys/shm.h>
#include <cmath>
#include <cstring>
#include <mutex>
#include <optional>
#include <thread>
#include <cstdlib>

namespace updraft::desk
{

bool X11Desktop::usable(std::string* why)
{
    const X x;
    int a = 0;
    int b = 0;
    int c = 0;
    int d = 0;

    if (!x)
    {
        *why = "unsupported: the X server cannot be reached";

        return false;
    }

    if (!XShmQueryExtension(x.d) || !XFixesQueryExtension(x.d, &a, &b))
    {
        *why = "unsupported: the X server lacks MIT-SHM or XFixes";

        return false;
    }

    if (XQueryExtension(x.d, "XWAYLAND", &a, &b, &c))
    {
        *why = "unsupported: this is XWayland, not the desktop";

        return false;
    }

    if (!XTestQueryExtension(x.d, &a, &b, &c, &d))
    {
        *why = "unsupported: the X server lacks XTest";

        return false;
    }

    return true;
}

bool X11Desktop::open(Scope scope, std::string* err)
{
    const std::lock_guard lock(m_lock);

    if (!m_x)
    {
        m_x = std::make_unique<X>();
    }

    if (!*m_x)
    {
        m_x.reset();

        *err = "the X server cannot be reached";

        return false;
    }

#ifdef UPDRAFT_DESK_XI
    if (scope == Scope::Control)
    {
        m_local.start();
    }
#else
    (void)scope;
#endif
    return true;
}

void X11Desktop::close()
{
    stopCapture();
    releaseAll();
#ifdef UPDRAFT_DESK_XI
    m_local.stop();
#endif

    const std::lock_guard lock(m_lock);

    m_x.reset();
}

std::vector<desk::Display> X11Desktop::displays()
{
    const std::lock_guard lock(m_lock);
    std::vector<desk::Display> out;

    if (m_x)
    {
        for (const X11DesktopMonitor& m : X11DesktopMonitor::all(*m_x))
        {
            out.push_back({ m.name, m.width, m.height, m.primary });
        }
    }

    return out;
}

bool X11Desktop::startCapture(int display, int maxFps, FrameSink sink, std::string* err)
{
    stopCapture();

    std::vector<X11DesktopMonitor> all;

    {
        const std::lock_guard lock(m_lock);

        if (m_x)
        {
            all = X11DesktopMonitor::all(*m_x);
        }
    }

    if (display < 0 || std::size_t(display) >= all.size())
    {
        *err = "no such display";

        return false;
    }

    auto grabber = std::make_shared<Grabber>(all[std::size_t(display)], maxFps, std::move(sink), m_pointerSink);

    if (!grabber->ready())
    {
        *err = "the X server does not share its screen's memory";

        return false;
    }

    m_capturing = true;

    auto work = [this, grabber]
    {
        if (!grabber->run(m_capturing))
        {
            ended("capture");
        }
    };

    m_thread = std::thread(std::move(work));
    return true;
}

bool X11Desktop::inject(const InputEvent& e, std::string* err)
{
    const std::lock_guard lock(m_lock);

    if (!m_x)
    {
        *err = "the desktop is not open";

        return false;
    }

    if (!post(e, err))
    {
        return false;
    }

    XFlush(m_x->d);
    m_held.note(e);
    return true;
}

void X11Desktop::releaseAll()
{
    const std::lock_guard lock(m_lock);

    std::string ignored;
    for (const InputEvent& e : m_held.takeReleases())
    {
        if (m_x)
        {
            post(e, &ignored);
        }
    }

    if (m_x)
    {
        XFlush(m_x->d);
    }
}

void X11Desktop::ended(const std::string& reason)
{
    EndedFn f;

    {
        const std::lock_guard lock(m_endedLock);

        f = m_ended;
    }

    if (f)
    {
        f(reason);
    }
}

bool X11Desktop::post(const InputEvent& e, std::string* err)
{
    ::Display* d = m_x->d;
    switch (e.kind)
    {
    case InputEvent::Kind::Move:
    {
        const auto all = X11DesktopMonitor::all(*m_x);

        if (e.display < 0 || std::size_t(e.display) >= all.size())
        {
            *err = "no such display";

            return false;
        }

        const X11DesktopMonitor& monitor = all[std::size_t(e.display)];

        return XTestFakeMotionEvent(d, -1, monitor.x + int(std::lround(e.x * (monitor.width - 1))),
                                    monitor.y + int(std::lround(e.y * (monitor.height - 1))), 0) != 0;
    }
    case InputEvent::Kind::Button:
    {
        static constexpr unsigned numbers[] = { 1, 3, 2, 8, 9 };

        return XTestFakeButtonEvent(d, numbers[int(e.button)], e.down, 0) != 0;
    }
    case InputEvent::Kind::Scroll:
        wheel(4, 5, m_wheelY.add(e.dy));
        wheel(6, 7, m_wheelX.add(e.dx));
        return true;
    case InputEvent::Kind::Key:
    {
        const auto code = KeyMap::evdev(e.usage);

        if (!code)
        {
            *err = "this key does not exist here";

            return false;
        }

        return XTestFakeKeyEvent(d, unsigned(*code) + 8, e.down, 0) != 0;
    }
    case InputEvent::Kind::Text:
        return type(e.text, err);
    }

    return false;
}

void X11Desktop::wheel(unsigned back, unsigned on, int notches)
{
    const unsigned button = notches < 0 ? back : on;
    for (int i = std::abs(notches); i > 0; --i)
    {
        XTestFakeButtonEvent(m_x->d, button, True, 0);
        XTestFakeButtonEvent(m_x->d, button, False, 0);
    }
}

std::optional<X11Desktop::Stroke> X11Desktop::strokeFor(char32_t c)
{
    const KeySym want = c == '\n' ? XK_Return : c == '\t' ? XK_Tab : c < 0x100 ? KeySym(c) : KeySym(0x01000000 | c);
    ::Display* d = m_x->d;
    XkbStateRec state{};

    XkbGetState(d, XkbUseCoreKbd, &state);

    int lo = 0;
    int hi = 0;

    XDisplayKeycodes(d, &lo, &hi);

    for (int level = 0; level < 4; ++level)
    {
        for (int k = lo; k <= hi; ++k)
        {
            if (const KeySym sym = XkbKeycodeToKeysym(d, KeyCode(k), state.group, level);
                sym == want || (c >= 0x100 && XConvertsTo(sym, c)))
            {
                return Stroke
                {
                    unsigned(k),
                    (level & 1) != 0,
                    (level & 2) != 0
                };
            }
        }
    }

    return std::nullopt;
}

bool X11Desktop::type(const std::string& utf8, std::string* err)
{
    std::vector<Stroke> strokes;

    const std::u16string units = base::Text::toUtf16(utf8);
    for (std::size_t i = 0; i < units.size(); ++i)
    {
        char32_t c = units[i];

        if (c >= 0xD800 && c < 0xDC00 && i + 1 < units.size())
        {
            c = 0x10000 + ((c - 0xD800) << 10) + (units[++i] - 0xDC00);
        }

        const auto stroke = strokeFor(c);

        if (!stroke)
        {
            *err = "the keyboard layout here has no key for a character of this text";

            return false;
        }

        strokes.push_back(*stroke);
    }

    ::Display* d = m_x->d;
    const unsigned shift = XKeysymToKeycode(d, XK_Shift_L);
    const unsigned altGr = XKeysymToKeycode(d, XK_ISO_Level3_Shift);
    for (const Stroke& s : strokes)
    {
        if (s.altGr && altGr == 0)
        {
            *err = "the keyboard layout here has no AltGr key";

            return false;
        }

        if (s.shift)
        {
            XTestFakeKeyEvent(d, shift, True, 0);
        }

        if (s.altGr)
        {
            XTestFakeKeyEvent(d, altGr, True, 0);
        }

        XTestFakeKeyEvent(d, s.key, True, 0);
        XTestFakeKeyEvent(d, s.key, False, 0);

        if (s.altGr)
        {
            XTestFakeKeyEvent(d, altGr, False, 0);
        }

        if (s.shift)
        {
            XTestFakeKeyEvent(d, shift, False, 0);
        }
    }

    return true;
}

std::unique_ptr<Desktop> LinuxBackends::x11(std::string* why)
{
    static const bool threads = XInitThreads() != 0; // before any other Xlib call of ours
    if (!threads || !X11Desktop::usable(why))
    {
        return nullptr;
    }

    return std::make_unique<X11Desktop>();
}

} // namespace updraft::desk
