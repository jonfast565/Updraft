#include "X11DesktopLocalEvents.h"

#include "updraft/desk/LocalHold.h"
#include "updraft/desk/LocalInput.h"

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
#include <cmath>
#include <cstring>
#include <iterator>
#include <map>
#include <thread>

namespace updraft::desk
{

#ifdef UPDRAFT_DESK_XI
desk::LocalInput X11DesktopLocalEvents::hold(bool on)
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

bool X11DesktopLocalEvents::start()
{
    int opcode = 0;
    int event = 0;
    int error = 0;
    int major = 2;
    int minor = 2;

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

    auto work = [this, opcode]
    {
        run(opcode);
    };

    m_thread = std::thread(std::move(work));
    return true;
}

void X11DesktopLocalEvents::run(int opcode)
{
    while (m_on)
    {
        readEvents(opcode);
        keepHold();
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }

    letGo();
}

void X11DesktopLocalEvents::readEvents(int opcode)
{
    while (XPending(m_x.d))
    {
        XEvent event;

        XNextEvent(m_x.d, &event);

        if (event.xcookie.type != GenericEvent || event.xcookie.extension != opcode)
        {
            continue;
        }

        if (m_grabbed.empty())
        {
            m_last = Clock::now();
        }
        else
        {
            heldEvent(event.xcookie);
        }
    }
}

std::map<int, bool> X11DesktopLocalEvents::real() const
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

bool X11DesktopLocalEvents::keys(const XIDeviceInfo& d)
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

bool X11DesktopLocalEvents::anyDown(int id) const
{
    bool down = false;
    XDevice* device = XOpenDevice(m_x.d, XID(id));
    XDeviceState* state = device ? XQueryDeviceState(m_x.d, device) : nullptr;

    const XInputClass* data = state ? state->data : nullptr;
    for (int i = 0; state && i < state->num_classes; ++i)
    {
        down |= isPressed(*data);
        data = reinterpret_cast<const XInputClass*>(reinterpret_cast<const char*>(data) + data->length);
    }

    if (state)
    {
        XFreeDeviceState(state);
    }

    if (device)
    {
        XCloseDevice(m_x.d, device);
    }

    return down;
}

bool X11DesktopLocalEvents::isPressed(const XInputClass& state)
{
    const auto isSet = [](char bits)
    {
        return bits != 0;
    };

    if (state.c_class == KeyClass)
    {
        const auto& keys = reinterpret_cast<const XKeyState&>(state).keys;

        return std::any_of(std::begin(keys), std::end(keys), isSet);
    }

    if (state.c_class == ButtonClass)
    {
        const auto& buttons = reinterpret_cast<const XButtonState&>(state).buttons;

        return std::any_of(std::begin(buttons), std::end(buttons), isSet);
    }

    return false;
}

void X11DesktopLocalEvents::keepHold()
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
    bool keyboard = false;
    bool down = false;
    bool ok = true;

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

bool X11DesktopLocalEvents::grab(int id)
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

void X11DesktopLocalEvents::letGo()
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

void X11DesktopLocalEvents::heldEvent(XGenericEventCookie& c)
{
    if ((c.evtype != XI_KeyPress && c.evtype != XI_KeyRelease) || !XGetEventData(m_x.d, &c))
    {
        return;
    }

    const auto& event = *static_cast<const XIDeviceEvent*>(c.data);
    const bool escape = XkbKeycodeToKeysym(m_x.d, KeyCode(event.detail), 0, 0) == XK_Escape;
    const bool repeats = (event.flags & XIKeyRepeat) != 0;
    const auto swallowed = repeats ? LocalHold::Answer::Swallowed
                                   : m_hold.key(std::uint32_t(event.detail), escape, c.evtype == XI_KeyPress);

    XFreeEventData(m_x.d, &c);

    if (swallowed != LocalHold::Answer::Out)
    {
        return;
    }

    letGo();

    if (m_out)
    {
        m_out();
    }
}

#endif

} // namespace updraft::desk
