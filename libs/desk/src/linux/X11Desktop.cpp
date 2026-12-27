// Linux on X11: XShm for the screen, with XDamage to know what changed, and XTest for input. X11 asks nobody, so
// Updraft's own consent is the only gate.
#include "LinuxBackends.h"
#include "LinuxSession.h"
#include "PointerTeller.h"

#include "updraft/base/Text.h"
#include "updraft/desk/KeyMap.h"
#include "updraft/desk/LocalHold.h"
#include "updraft/desk/Pixels.h"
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

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <thread>

namespace updraft::desk
{

namespace
{

// Xlib ends the program on any error unless told otherwise. Errors on our own connections (a monitor that changed its
// size under a grab, a server without shared memory) are only counted; everyone else's go where they went before.
class Errors
{
public:
    static void watch(::Display* d) { change(d, true); }

    static void forget(::Display* d) { change(d, false); }

    static int count() { return s_count; }

private:
    static void change(::Display* d, bool add)
    {
        static const bool once = []
        {
            s_before = XSetErrorHandler(&handle);
            return true;
        }();
        (void)once;
        const std::lock_guard lock(s_lock);

        if (add)
        {
            s_ours.insert(d);
        }
        else
        {
            s_ours.erase(d);
        }
    }

    static int handle(::Display* d, XErrorEvent* e)
    {
        {
            const std::lock_guard lock(s_lock);

            if (s_ours.contains(d))
            {
                ++s_count;
                return 0;
            }
        }

        return s_before ? s_before(d, e) : 0;
    }

    static inline std::mutex s_lock;
    static inline std::set<::Display*> s_ours;
    static inline std::atomic<int> s_count{ 0 };
    static inline XErrorHandler s_before = nullptr;
};

// A connection of its own for each thread that needs one: Xlib calls block each other on a shared one.
class X
{
public:
    X()
        : d(XOpenDisplay(nullptr))
    {
        if (d)
        {
            Errors::watch(d);
        }
    }

    ~X()
    {
        if (!d)
        {
            return;
        }

        XCloseDisplay(d);
        Errors::forget(d);
    }

    X(const X&) = delete;
    X& operator=(const X&) = delete;

    explicit operator bool() const { return d != nullptr; }

    ::Window root() const { return DefaultRootWindow(d); }

    ::Display* d;
};

struct Monitor
{
    std::string name;
    int x = 0, y = 0, width = 0, height = 0;
    bool primary = false;

    static std::vector<Monitor> all(const X& x)
    {
        std::vector<Monitor> out;
#ifdef UPDRAFT_DESK_XRANDR
        int n = 0;

        if (XRRMonitorInfo* m = XRRGetMonitors(x.d, x.root(), True, &n))
        {
            for (int i = 0; i < n; ++i)
            {
                char* name = XGetAtomName(x.d, m[i].name);
                out.push_back({ name ? name : "Display", m[i].x, m[i].y, m[i].width, m[i].height, m[i].primary != 0 });

                if (name)
                {
                    XFree(name);
                }
            }

            XRRFreeMonitors(m);
        }
#endif

        if (out.empty())
        {
            out.push_back(
            {
                "Screen", 0, 0, DisplayWidth(x.d, DefaultScreen(x.d)), DisplayHeight(x.d, DefaultScreen(x.d)), true
            });
        }

        return out;
    }
};

// A picture of one monitor in memory shared with the X server.
class ShmImage
{
public:
    ShmImage(const X& x, int width, int height)
        : m_x(x)
    {
        const int screen = DefaultScreen(x.d);
        m_image = XShmCreateImage(x.d, DefaultVisual(x.d, screen), unsigned(DefaultDepth(x.d, screen)), ZPixmap,
                                  nullptr, &m_info, unsigned(width), unsigned(height));

        if (!m_image)
        {
            return;
        }

        // only the usual layout: 32 bits a pixel, blue first
        const bool usual =
            m_image->bits_per_pixel == 32 && m_image->byte_order == LSBFirst && m_image->red_mask == 0xFF0000;
        if (usual)
        {
            m_info.shmid = shmget(IPC_PRIVATE, std::size_t(m_image->bytes_per_line) * std::size_t(m_image->height),
                                  IPC_CREAT | 0600);
        }

        if (m_info.shmid < 0)
        {
            return;
        }

        void* at = shmat(m_info.shmid, nullptr, 0);
        if (at != reinterpret_cast<void*>(-1))
        {
            m_info.shmaddr = m_image->data = static_cast<char*>(at);
            m_info.readOnly = False;
            const int before = Errors::count();
            m_attached = XShmAttach(x.d, &m_info) != 0;
            XSync(x.d, False);
            m_attached = m_attached && Errors::count() == before;
        }

        shmctl(m_info.shmid, IPC_RMID, nullptr); // goes away with its last user, however we end
    }

    ~ShmImage()
    {
        if (m_attached)
        {
            XShmDetach(m_x.d, &m_info);
        }

        if (m_info.shmaddr)
        {
            shmdt(m_info.shmaddr);
        }

        if (m_image)
        {
            m_image->data = nullptr;
            XDestroyImage(m_image);
        }
    }

    ShmImage(const ShmImage&) = delete;
    ShmImage& operator=(const ShmImage&) = delete;

    bool ok() const { return m_attached; }

    bool grab(int x, int y) { return XShmGetImage(m_x.d, m_x.root(), m_image, x, y, AllPlanes) != 0; }

    const std::uint8_t* data() const { return reinterpret_cast<const std::uint8_t*>(m_image->data); }

    int stride() const { return m_image->bytes_per_line; }

private:
    const X& m_x;
    XImage* m_image = nullptr;
    XShmSegmentInfo m_info{ 0, -1, nullptr, False };
    bool m_attached = false;
};

// Pictures of one monitor, on its own thread and connection.
class Grabber
{
public:
    // With `apart` the pointer goes there, and is not drawn in.
    Grabber(const Monitor& m, int fps, Desktop::FrameSink sink, Desktop::PointerSink apart)
        : m_monitor(m),
          m_fps(fps),
          m_sink(std::move(sink)),
          m_apart(std::move(apart))
    {}

    bool ready()
    {
        if (!m_x || !XShmQueryExtension(m_x.d))
        {
            return false;
        }

        m_image.emplace(m_x, m_monitor.width, m_monitor.height);

#ifdef UPDRAFT_DESK_XDAMAGE
        int error = 0;
        if (XDamageQueryExtension(m_x.d, &m_damageEvent, &error))
        {
            m_damage = XDamageCreate(m_x.d, m_x.root(), XDamageReportNonEmpty);
        }
#endif

        return m_image->ok();
    }

    // False when the X server went away.
    bool run(const std::atomic<bool>& on)
    {
        const auto every = std::chrono::nanoseconds(1'000'000'000 / m_fps);
        auto due = Clock::now();
        bool first = true;
        while (on)
        {
            due = std::max(due + every, Clock::now());
            Frame f;
            f.captured = Clock::now();
            const bool any = changed(&f.dirty);

            if (m_apart)
            {
                tellPointer();
            }

            if (any || (!m_apart && movePointer(&f.dirty)) || first)
            {
                if (first)
                {
                    f.dirty.clear();
                }

                if (!m_image->grab(m_monitor.x, m_monitor.y))
                {
                    return false;
                }

                auto p = std::make_shared<Picture>(m_monitor.width, m_monitor.height);
                Pixels::copy(m_image->data(), m_image->stride(), p.get(), { 0, 0, p->width(), p->height() });

                if (!m_apart)
                {
                    Pixels::drawPointer(p.get(), m_pointer, m_pointerX, m_pointerY);
                }

                f.image = std::move(p);
                m_sink(std::move(f));
                first = false;
            }

            std::this_thread::sleep_until(due);
        }

        return true;
    }

private:
    // Without XDamage anything may have changed, and the codec finds out what did.
    bool changed(std::vector<Rect>* dirty)
    {
#ifdef UPDRAFT_DESK_XDAMAGE
        if (m_damage)
        {
            bool any = false;

            while (XPending(m_x.d))
            {
                XEvent e;
                XNextEvent(m_x.d, &e);
                any = any || e.type == m_damageEvent + XDamageNotify;
            }

            if (!any)
            {
                return false;
            }

            const XserverRegion region = XFixesCreateRegion(m_x.d, nullptr, 0);
            XDamageSubtract(m_x.d, m_damage, 0, region);

            int n = 0;
            if (XRectangle* r = XFixesFetchRegion(m_x.d, region, &n))
            {
                for (int i = 0; i < n; ++i)
                {
                    dirty->push_back({ r[i].x - m_monitor.x, r[i].y - m_monitor.y, r[i].width, r[i].height });
                }

                XFree(r);
            }

            XFixesDestroyRegion(m_x.d, region);

            if (m_apart)
            {
                return true;
            }

            // the pointer is drawn by us: both its places count as changed
            const Rect was{ m_pointerX, m_pointerY, m_pointer.width, m_pointer.height };
            dirty->push_back(was);
            readPointer();
            dirty->push_back({ m_pointerX, m_pointerY, m_pointer.width, m_pointer.height });
            return true;
        }
#endif

        if (!m_apart)
        {
            readPointer();
        }

        dirty->clear();
        return true;
    }

    void tellPointer()
    {
        const unsigned long serial = m_pointerSerial;
        readPointer();
        const int x = m_pointerX + m_hotX, y = m_pointerY + m_hotY;
        const bool here = x >= 0 && y >= 0 && x < m_monitor.width && y < m_monitor.height;
        m_apart.tell(here, x, y, m_monitor.width, m_monitor.height,
                     serial == m_pointerSerial ? nullptr : PointerPack::look(m_pointer, m_hotX, m_hotY));
    }

    bool movePointer(std::vector<Rect>* dirty)
    {
        const Rect was{ m_pointerX, m_pointerY, m_pointer.width, m_pointer.height };
        const unsigned long serial = m_pointerSerial;
        readPointer();

        if (was.x == m_pointerX && was.y == m_pointerY && serial == m_pointerSerial)
        {
            return false;
        }

        *dirty =
        {
            was,
            {
                m_pointerX,
                m_pointerY,
                m_pointer.width,
                m_pointer.height
            }
        };

        return true;
    }

    void readPointer()
    {
        XFixesCursorImage* c = XFixesGetCursorImage(m_x.d);

        if (!c)
        {
            return;
        }

        m_pointerX = c->x - c->xhot - m_monitor.x;
        m_pointerY = c->y - c->yhot - m_monitor.y;

        if (c->cursor_serial != m_pointerSerial)
        {
            m_pointerSerial = c->cursor_serial;
            m_pointer.width = c->width;
            m_pointer.height = c->height;
            m_hotX = c->xhot;
            m_hotY = c->yhot;
            m_pointer.argb.assign(c->pixels, c->pixels + std::size_t(c->width) * c->height); // longs with 32 bits used
        }

        XFree(c);
    }

    X m_x;
    Monitor m_monitor;
    int m_fps;
    Desktop::FrameSink m_sink;
    std::optional<ShmImage> m_image;
    PointerShape m_pointer;
    PointerTeller m_apart;
    int m_pointerX = 0, m_pointerY = 0, m_hotX = 0, m_hotY = 0;
    unsigned long m_pointerSerial = 0;
#ifdef UPDRAFT_DESK_XDAMAGE
    Damage m_damage = 0;
    int m_damageEvent = 0;
#endif
};

#ifdef UPDRAFT_DESK_XI
// The person's own input: raw events, listened for on every device but XTest's own (Xlib does not say reliably which
// device a raw event came from, so ours are never asked for). Only that something happened is noted, never what.
// Held, those devices are grabbed: the X server takes a grabbed one off the pointer and keyboard everybody shares, and gives it back when this
// connection is gone.
class LocalEvents
{
public:
    explicit LocalEvents(std::function<void()> out = {})
        : m_out(std::move(out))
    {}

    ~LocalEvents() { stop(); }

    desk::LocalInput hold(bool on)
    {
        if (!m_thread.joinable())
        {
            return on ? desk::LocalInput::Cannot : desk::LocalInput::Free;
        }

        m_hold.set(on);

        for (int i = 0; !on && m_now == desk::LocalInput::Held && i < 100; ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }

        return m_now;
    }

    bool start()
    {
        int opcode = 0, event = 0, error = 0, major = 2, minor = 2;

        if (m_thread.joinable())
        {
            return true;
        }

        if (!m_x || !XQueryExtension(m_x.d, "XInputExtension", &opcode, &event, &error) ||
            XIQueryVersion(m_x.d, &major, &minor) != Success)
        {
            return false;
        }

        unsigned char bits[XIMaskLen(XI_LASTEVENT)] = {};

        for (const int e : { XI_RawMotion, XI_RawButtonPress, XI_RawKeyPress })
        {
            XISetMask(bits, e);
        }

        std::vector<XIEventMask> masks;

        for (const auto& [id, keyboard] : real())
        {
            masks.push_back({ id, int(sizeof bits), bits });
        }

        if (masks.empty())
        {
            return false;
        }

        XISelectEvents(m_x.d, m_x.root(), masks.data(), int(masks.size()));
        XSync(m_x.d, False);
        m_on = true;
        m_thread = std::thread(
            [this, opcode]
            {
                run(opcode);
            });
        return true;
    }

    void stop()
    {
        m_on = false;

        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    Clock::time_point last() const { return m_last; }

private:
    void run(int opcode)
    {
        while (m_on)
        {
            while (XPending(m_x.d))
            {
                XEvent e;
                XNextEvent(m_x.d, &e);

                if (e.xcookie.type != GenericEvent || e.xcookie.extension != opcode)
                {
                    continue;
                }

                if (m_grabbed.empty())
                {
                    m_last = Clock::now();
                }
                else
                {
                    heldEvent(e.xcookie);
                }
            }

            keepHold();
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }

        letGo();
    }

    // Everything a hand can move or press; whether it is a keyboard.
    std::map<int, bool> real() const
    {
        std::map<int, bool> out;
        int n = 0;
        XIDeviceInfo* all = XIQueryDevice(m_x.d, XIAllDevices, &n);

        for (int i = 0; all && i < n; ++i)
        {
            const int use = all[i].use;
            const bool slave = use == XISlavePointer || use == XISlaveKeyboard ||
                               (use == XIFloatingSlave && m_grabbed.contains(all[i].deviceid));
            if (slave && !std::strstr(all[i].name, "XTEST"))
            {
                out[all[i].deviceid] = keys(all[i]);
            }
        }

        if (all)
        {
            XIFreeDeviceInfo(all);
        }

        return out;
    }

    static bool keys(const XIDeviceInfo& d)
    {
        for (int i = 0; i < d.num_classes; ++i)
        {
            if (d.classes[i]->type == XIKeyClass &&
                reinterpret_cast<const XIKeyClassInfo*>(d.classes[i])->num_keycodes > 50)
            {
                return true; // not a power button
            }
        }

        return false;
    }

    bool anyDown(int id) const
    {
        bool down = false;
        XDevice* d = XOpenDevice(m_x.d, XID(id));
        XDeviceState* s = d ? XQueryDeviceState(m_x.d, d) : nullptr;

        const XInputClass* c = s ? s->data : nullptr;
        for (int i = 0; s && i < s->num_classes; ++i)
        {
            if (c->c_class == KeyClass)
            {
                for (const char b : reinterpret_cast<const XKeyState*>(c)->keys)
                {
                    down |= b != 0;
                }
            }

            if (c->c_class == ButtonClass)
            {
                for (const char b : reinterpret_cast<const XButtonState*>(c)->buttons)
                {
                    down |= b != 0;
                }
            }

            c = reinterpret_cast<const XInputClass*>(reinterpret_cast<const char*>(c) + c->length);
        }

        if (s)
        {
            XFreeDeviceState(s);
        }

        if (d)
        {
            XCloseDevice(m_x.d, d);
        }

        return down;
    }

    void keepHold()
    {
        if (!m_hold.on())
        {
            return letGo();
        }

        if (Clock::now() - m_looked < std::chrono::milliseconds(500))
        {
            return; // and what was plugged in since
        }

        m_looked = Clock::now();
        const auto all = real();
        bool keyboard = false, down = false, ok = true;

        for (const auto& [id, k] : all)
        {
            keyboard |= k;
            down |= !m_grabbed.contains(id) && anyDown(id);
        }

        if (down)
        {
            return; // its release would be lost
        }

        for (const auto& [id, k] : all)
        {
            ok = ok && (m_grabbed.contains(id) || grab(id));
        }

        if (!ok || !keyboard)
        {
            letGo(); // a mouse alone: there would be no Escape to press
        }

        m_now = m_grabbed.empty() ? desk::LocalInput::Cannot : desk::LocalInput::Held;
    }

    bool grab(int id)
    {
        unsigned char bits[XIMaskLen(XI_LASTEVENT)] = {};

        for (const int e : { XI_Motion, XI_ButtonPress, XI_ButtonRelease, XI_KeyPress, XI_KeyRelease })
        {
            XISetMask(bits, e);
        }

        XIEventMask mask{ id, int(sizeof bits), bits };
        if (XIGrabDevice(m_x.d, id, m_x.root(), CurrentTime, None, XIGrabModeAsync, XIGrabModeAsync, False, &mask) !=
            XIGrabSuccess)
        {
            return false;
        }

        m_grabbed.insert(id);
        return true;
    }

    void letGo()
    {
        m_now = desk::LocalInput::Free;

        if (m_grabbed.empty())
        {
            return;
        }

        for (const int id : m_grabbed)
        {
            XIUngrabDevice(m_x.d, id, CurrentTime);
        }

        XSync(m_x.d, False);
        m_grabbed.clear();
        m_looked = {};
    }

    void heldEvent(XGenericEventCookie& c)
    {
        if ((c.evtype != XI_KeyPress && c.evtype != XI_KeyRelease) || !XGetEventData(m_x.d, &c))
        {
            return;
        }

        const auto& e = *static_cast<const XIDeviceEvent*>(c.data);
        const bool escape = XkbKeycodeToKeysym(m_x.d, KeyCode(e.detail), 0, 0) == XK_Escape;
        const bool repeats = (e.flags & XIKeyRepeat) != 0;
        const auto a = repeats ? LocalHold::Answer::Swallowed
                               : m_hold.key(std::uint32_t(e.detail), escape, c.evtype == XI_KeyPress);
        XFreeEventData(m_x.d, &c);

        if (a != LocalHold::Answer::Out)
        {
            return;
        }

        letGo();

        if (m_out)
        {
            m_out();
        }
    }

    X m_x;
    const std::function<void()> m_out;
    LocalHold m_hold;
    std::set<int> m_grabbed; // the thread's, as the next
    Clock::time_point m_looked{};
    std::atomic<desk::LocalInput> m_now{ desk::LocalInput::Free };
    std::atomic<bool> m_on{ false };
    std::atomic<Clock::time_point> m_last
    {
        Clock::time_point{}
    };
    std::thread m_thread;
};
#endif

class X11Desktop final : public Desktop
{
public:
#ifdef UPDRAFT_DESK_XI
    X11Desktop()
        : m_tells(LocalEvents().start())
    {} // whether this server lets us tell the person's input from ours
#endif
    ~X11Desktop() override { close(); }

    // Whether the server has what this needs. It opens a connection and closes it again.
    static bool usable(std::string* why)
    {
        const X x;
        int a = 0, b = 0, c = 0, d = 0;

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

    std::string backend() const override { return "x11"; }

    Permissions permissions() override
    {
        Permissions p;
#ifdef UPDRAFT_DESK_XI
        p.localInput = m_tells;
#endif
        return p;
    }

    SessionState sessionState() override { return m_session.state(); }

    bool open(Scope scope, std::string* err) override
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

    void close() override
    {
        stopCapture();
        releaseAll();
#ifdef UPDRAFT_DESK_XI
        m_local.stop();
#endif
        const std::lock_guard lock(m_lock);
        m_x.reset();
    }

    std::vector<desk::Display> displays() override
    {
        const std::lock_guard lock(m_lock);
        std::vector<desk::Display> out;

        if (m_x)
        {
            for (const Monitor& m : Monitor::all(*m_x))
            {
                out.push_back({ m.name, m.width, m.height, m.primary });
            }
        }

        return out;
    }

    bool startCapture(int display, int maxFps, FrameSink sink, std::string* err) override
    {
        stopCapture();
        std::vector<Monitor> all;

        {
            const std::lock_guard lock(m_lock);

            if (m_x)
            {
                all = Monitor::all(*m_x);
            }
        }

        if (display < 0 || std::size_t(display) >= all.size())
        {
            *err = "no such display";
            return false;
        }

        auto g = std::make_shared<Grabber>(all[std::size_t(display)], maxFps, std::move(sink), m_pointerSink);

        if (!g->ready())
        {
            *err = "the X server does not share its screen's memory";
            return false;
        }

        m_capturing = true;
        m_thread = std::thread(
            [this, g]
            {
                if (!g->run(m_capturing))
                {
                    ended("capture");
                }
            });
        return true;
    }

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

    bool inject(const InputEvent& e, std::string* err) override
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

    void releaseAll() override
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
#ifdef UPDRAFT_DESK_XI
    desk::LocalInput holdLocal(bool on) override { return m_local.hold(on); }

    Clock::time_point lastLocalInput() override { return m_local.last(); }
#endif
    void onEnded(EndedFn f) override
    {
        const std::lock_guard lock(m_endedLock);
        m_ended = std::move(f);
    }

private:
    void ended(const std::string& reason)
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

    bool post(const InputEvent& e, std::string* err)
    {
        ::Display* d = m_x->d;
        switch (e.kind)
        {
        case InputEvent::Kind::Move:
        {
            const auto all = Monitor::all(*m_x);

            if (e.display < 0 || std::size_t(e.display) >= all.size())
            {
                *err = "no such display";
                return false;
            }

            const Monitor& m = all[std::size_t(e.display)];
            return XTestFakeMotionEvent(d, -1, m.x + int(std::lround(e.x * (m.width - 1))),
                                        m.y + int(std::lround(e.y * (m.height - 1))), 0) != 0;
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

    void wheel(unsigned back, unsigned on, int notches)
    {
        const unsigned button = notches < 0 ? back : on;
        for (int i = std::abs(notches); i > 0; --i)
        {
            XTestFakeButtonEvent(m_x->d, button, True, 0);
            XTestFakeButtonEvent(m_x->d, button, False, 0);
        }
    }

    // Finds the key and the shift state that make each character in the current layout. A character the layout does
    // not have is an error before anything of the text is typed.
    struct Stroke
    {
        unsigned key = 0;
        bool shift = false, altGr = false;
    };

    std::optional<Stroke> strokeFor(char32_t c)
    {
        const KeySym want = c == '\n' ? XK_Return : c == '\t' ? XK_Tab : c < 0x100 ? KeySym(c) : KeySym(0x01000000 | c);
        ::Display* d = m_x->d;
        XkbStateRec state{};
        XkbGetState(d, XkbUseCoreKbd, &state);
        int lo = 0, hi = 0;
        XDisplayKeycodes(d, &lo, &hi);

        for (int level = 0; level < 4; ++level)
        {
            for (int k = lo; k <= hi; ++k)
            {
                if (const KeySym s = XkbKeycodeToKeysym(d, KeyCode(k), state.group, level);
                    s == want || (c >= 0x100 && XConvertsTo(s, c)))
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

    // Older layouts name some characters by their own keysym instead of the Unicode one; the euro is the common case.
    static bool XConvertsTo(KeySym s, char32_t c) { return c == 0x20AC && s == XK_EuroSign; }

    bool type(const std::string& utf8, std::string* err)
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

            const auto s = strokeFor(c);

            if (!s)
            {
                *err = "the keyboard layout here has no key for a character of this text";
                return false;
            }

            strokes.push_back(*s);
        }

        ::Display* d = m_x->d;
        const unsigned shift = XKeysymToKeycode(d, XK_Shift_L), altGr = XKeysymToKeycode(d, XK_ISO_Level3_Shift);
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

    std::mutex m_lock, m_endedLock;
    std::unique_ptr<X> m_x; // input and the monitor list
    HeldInput m_held;
    WheelNotches m_wheelX, m_wheelY;
    LinuxSession m_session;
    EndedFn m_ended;
    PointerSink m_pointerSink; // the session's thread
    std::thread m_thread;
    std::atomic<bool> m_capturing{ false };
#ifdef UPDRAFT_DESK_XI
    LocalEvents m_local
    {
        [this]
        {
            ended("ended-here");
        }
    };
    const bool m_tells;
#endif
};

} // namespace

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
