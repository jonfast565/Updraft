#include "MacInput.h"

#include "Mixed.h"
#include "MacSystem.h"
#include "updraft/desk/KeyMap.h"
#include "updraft/legacy/Charset.h"

#include <Events.h>
#include <LowMem.h>
#include <OSUtils.h>
#include <Resources.h>
#include <TextUtils.h>
#include <Timer.h>

namespace updraft::macos9
{

using desk::InputEvent;

namespace
{

// The system's variables, by their places in Inside Macintosh. The timer reads and writes them, so nothing of them is kept in a register.
template <typename T>
volatile T& global(unsigned long at)
{
    return *reinterpret_cast<volatile T*>(at);
}

constexpr unsigned long kKeyMap = 0x0174, kButtonState = 0x0172, kNewestMouse = 0x0828, kRawMouse = 0x082C,
                        kMouse = 0x0830, kMouseNew = 0x08CE, kMouseCoupled = 0x08CF, kMenuBarHeight = 0x0BAA,
                        kTicks = 0x016A;

struct Modifier
{
    int key, bit;
};

enum : int
{
    kControl = 0x1000
}; // controlKey of Apple's Events.h; Retro68's leaves it out

constexpr Modifier kModifiers[] =
{
    {
        0x37,
        cmdKey
    },
    {
        0x38,
        shiftKey
    },
    {
        0x3A,
        optionKey
    },
    {
        0x3B,
        kControl
    }
};

int leftOne(int key) // the keys on the right are told apart by few programs, and by no older system
{
    return key == 0x36 ? 0x37 : key == 0x3C ? 0x38 : key == 0x3D ? 0x3A : key == 0x3E ? 0x3B : key;
}

TMTask s_task;

// PostEvent that gives back the event in the system's queue, to say where and with which keys it was. 68K programs have no function for it, only the trap.
class Queue
{
public:
    static EvQElPtr add(short what, long message)
    {
#ifdef __m68k__
        register long event asm("a0") = what;
        register long result asm("d0") = message;
        asm volatile(".short 0xA12F" : "+a"(event), "+d"(result) : : "d1", "d2", "a1", "cc", "memory");
        return short(result) == noErr ? reinterpret_cast<EvQElPtr>(event) : nullptr;
#else
        EvQElPtr event = nullptr;
        return PPostEvent(what, message, &event) == noErr ? event : nullptr;
#endif
    }
};

} // namespace

void MacInput::start()
{
    constexpr unsigned long kTimer = 0xB802; // Apple's uppTimerProcInfo: the task's address in A1
    static const UniversalProcPtr routine = Mixed::routine(&tick, kTimer);

    if (s_running || !routine)
    {
        return;
    }

    s_out = s_in;
    s_pressed = false;
    s_down = false;
    s_wasDown = false;
    s_clicked = 0;
    s_next = 0;
    s_button = {};
    alive();
    s_task = {};
    s_task.tmAddr = reinterpret_cast<ProcPtr>(routine);
    s_running = true;
    InsTime(reinterpret_cast<QElemPtr>(&s_task));
    PrimeTime(reinterpret_cast<QElemPtr>(&s_task), kEvery);
}

void MacInput::stop()
{
    if (!s_running)
    {
        return;
    }

    s_running = false;
    RmvTime(reinterpret_cast<QElemPtr>(&s_task));

    while (s_out != s_in)
    { // what is held is let go, and what was only to come is not begun
        const Step s = s_steps[s_out % kSteps];
        s_out = s_out + 1;

        if (s.what == Do::Up && s_down)
        {
            post(mouseUp, s);
        }

        if (s.what == Do::Up && s_down)
        {
            global<Byte>(kButtonState) = 0x80;
            s_down = false;
        }

        if ((s.what == Do::Modifiers || s.what == Do::Key) && !(s.message >> 31))
        {
            mark(s.code, false);
        }
    }
}

void MacInput::alive()
{
    s_alive = TickCount();
}

void MacInput::watch(const Rect& button)
{
    s_button = button;
}

bool MacInput::inject(const InputEvent& event, int width, int height)
{
    if (!s_running)
    {
        return false;
    }

    bool all = true;

    for (const InputEvent& e : m_clicks.take(event))
    {
        all &= act(e, width, height);
    }

    return all;
}

bool MacInput::act(const InputEvent& e, int width, int height)
{
    switch (e.kind)
    {
    case InputEvent::Kind::Move:
        m_at = { short(e.y * (height - 1) + 0.5), short(e.x * (width - 1) + 0.5) };
        return put({ Do::Move, 0, 0, m_at, 0 });
    case InputEvent::Kind::Button:
        return button(e.button, e.down);
    case InputEvent::Kind::Key:
        return key(e.usage, e.down);
    case InputEvent::Kind::Text:
        return type(e.text);
    case InputEvent::Kind::Scroll:
        return false; // no Mac of that time knows a wheel
    }

    return false;
}

// The other button is a click with the Control key, as these Macs have it.
bool MacInput::button(fleet::MouseButton which, bool down)
{
    if (which == fleet::MouseButton::Middle)
    {
        return false;
    }

    const int modifiers = m_modifiers | (which == fleet::MouseButton::Right ? int(kControl) : 0);
    return put({ down ? Do::Down : Do::Up, 0, short(modifiers), m_at, 0 });
}

bool MacInput::key(std::uint16_t usage, bool down)
{
    const auto mac = desk::KeyMap::macKey(usage);

    if (!mac || *mac > 0x7F)
    {
        return false;
    }

    const int key = leftOne(*mac);
    const std::uint32_t pressed = down ? 0x80000000u : 0;

    for (const Modifier& m : kModifiers)
    {
        if (m.key != key)
        {
            continue;
        }

        m_modifiers = down ? m_modifiers | m.bit : m_modifiers & ~m.bit;
        return put({ Do::Modifiers, std::uint8_t(key), short(m_modifiers), m_at, pressed });
    }

    const unsigned long made = translated(key | (down ? 0 : 0x80), m_modifiers);

    // Two characters: the accent of a dead key, and the letter it did not go with.
    if (const unsigned long first = made >> 16 & 0xFF; first && down)
    {
        put({ Do::Key, std::uint8_t(key), short(m_modifiers), m_at, pressed | std::uint32_t(first) });
    }

    if (!(made & 0xFF) && down)
    {
        return true;
    }

    return put({ Do::Key, std::uint8_t(key), short(m_modifiers), m_at, pressed | std::uint32_t(made & 0xFF) });
}

bool MacInput::type(const std::string& utf8)
{
    for (const char c : legacy::Charset::fromUtf8(utf8, legacy::Charset::Name::MacRoman))
    {
        typeOne(static_cast<unsigned char>(c == '\n' ? '\r' : c));
    }

    return true;
}

// Programs go by the character; the key's number is the one that has it, or that of A.
void MacInput::typeOne(unsigned char c)
{
    const Step nothing
    {
        Do::Key,
        0,
        0,
        m_at,
        c
    };

    for (const int modifiers : { 0, int(shiftKey), int(optionKey), int(shiftKey | optionKey) })
    {
        for (int key = 0; key < 0x40; ++key)
        {
            if (translated(key, modifiers) != c)
            {
                continue;
            }

            put({ Do::Key, std::uint8_t(key), short(modifiers), m_at, 0x80000000u | c });
            put({ Do::Key, std::uint8_t(key), short(modifiers), m_at, c });
            return;
        }
    }

    put({ Do::Key, 0, 0, m_at, 0x80000000u | c });
    put(nothing);
}

// The one in use; the system keeps a pointer to it.
const void* MacInput::layout()
{
    constexpr short kLayoutInUse = 38; // Apple's smKCHRCache
    if (!MacSystem::before7())
    {
        return reinterpret_cast<const void*>(GetScriptManagerVariable(kLayoutInUse));
    }

    static const Handle keys = []
    {
        constexpr short kRoman = 0, kLayoutOfScript = 32; // Apple's smRoman and smScriptKeys
        Handle h = GetResource('KCHR', short(GetScriptVariable(kRoman, kLayoutOfScript)));

        if (!h)
        {
            h = GetResource('KCHR', 0);
        }

        if (h)
        {
            HLock(h);
        }

        return h;
    }();
    return keys ? *keys : nullptr;
}

unsigned long MacInput::translated(int key, int modifiers)
{
    std::uint32_t state = 0;
    const void* keys = layout();
    return keys ? KeyTranslate(static_cast<Ptr>(const_cast<void*>(keys)), std::uint16_t(modifiers | key), &state) : 0;
}

bool MacInput::put(const Step& step)
{
    if (s_in - s_out >= unsigned(kSteps))
    {
        return false;
    }

    s_steps[s_in % kSteps] = step;
    s_in = s_in + 1;
    return true;
}

// From here on everything runs at interrupt time: no memory is asked for, and nothing of the Toolbox but PostEvent.
void MacInput::tick()
{
    if (!s_running)
    {
        return;
    }

    watchButton();
    play();
    freeFromMenu();
    PrimeTime(reinterpret_cast<QElemPtr>(&s_task), kEvery);
}

void MacInput::watchButton()
{
    const bool down = !(global<Byte>(kButtonState) & 0x80);

    const Point at =
    {
        global<short>(kMouse),
        global<short>(kMouse + 2)
    };

    const Rect& b = s_button;
    if (down && !s_wasDown && at.v >= b.top && at.v < b.bottom && at.h >= b.left && at.h < b.right)
    {
        s_pressed = true;
    }

    s_wasDown = down;
}

void MacInput::play()
{
    const unsigned long now = global<unsigned long>(kTicks);

    if (s_pressed || now < s_next || s_in == s_out)
    {
        return;
    }

    Step s = s_steps[s_out % kSteps];
    // The system's queue holds twenty and forgets the oldest. And a program that is busy sees a press later: until then the button stays down,
    // or a menu would be opened by a click.
    constexpr int kRoom = 8;
    constexpr unsigned long kLong = 32, kShort = 3, kBusy = 180;
    const unsigned long held = s.at.v < global<short>(kMenuBarHeight) ? kLong : kShort;

    if ((s.what == Do::Key || s.what == Do::Down) && queued() > kRoom)
    {
        return;
    }

    if (s.what == Do::Up && queued(mouseDown) && now - s_clicked < kBusy)
    {
        s_next = now + held;
        return;
    }

    s_out = s_out + 1;

    if (s.what == Do::Move)
    { // a movement with the button up may be shortened
        while (!s_down && s_out != s_in && s_steps[s_out % kSteps].what == Do::Move)
        {
            s = s_steps[s_out % kSteps];
            s_out = s_out + 1;
        }

        return moveTo(s.at);
    }

    if (s.what == Do::Modifiers)
    {
        return mark(s.code, s.message >> 31);
    }

    if (s.what == Do::Key)
    {
        mark(s.code, s.message >> 31);
        return post(s.message >> 31 ? keyDown : keyUp, s);
    }

    s_down = s.what == Do::Down;
    global<Byte>(kButtonState) = s_down ? 0 : 0x80;
    post(s_down ? mouseDown : mouseUp, s);

    if (s_down)
    {
        s_next =
            now + held; // in the menu bar so long that Mac OS 8 and 9 don't leave the menu open: nobody else runs then
    }

    s_clicked = now;
}

// Some menus in windows stay open all the same. A click where there is nothing closes them; anywhere else it would only come to the menu bar's corner.
void MacInput::freeFromMenu()
{
    constexpr unsigned long kPatience = 150, kLater = 900; // ticks: 2.5 and 15 seconds
    const unsigned long now = global<unsigned long>(kTicks);

    if (!s_clicked || s_down || s_in != s_out || now - s_clicked < kPatience || now - s_alive < kPatience)
    {
        return;
    }

    const bool ours = now - s_clicked < kLater;
    s_clicked = 0;

    if (!ours)
    {
        return;
    }

    const Point before =
    {
        global<short>(kMouse),
        global<short>(kMouse + 2)
    };

    const Point corner =
    {
        0,
        0
    };

    put({ Do::Move, 0, 0, corner, 0 });
    put({ Do::Down, 0, 0, corner, 0 });
    put({ Do::Up, 0, 0, corner, 0 });
    put({ Do::Move, 0, 0, before, 0 });
}

void MacInput::moveTo(Point at)
{
    for (const unsigned long where : { kNewestMouse, kRawMouse })
    {
        global<short>(where) = at.v;
        global<short>(where + 2) = at.h;
    }

    global<Byte>(kMouseNew) = global<Byte>(kMouseCoupled); // the system's own cursor task does the rest
}

void MacInput::post(short what, const Step& s)
{
    const long message =
        what == mouseDown || what == mouseUp ? 0 : long(std::uint32_t(s.code) << 8 | (s.message & 0xFF));
    const EvQElPtr event = Queue::add(what, message);

    if (!event)
    {
        return; // keyUp is nobody's, as a rule
    }

    event->evtQWhere = s.at;
    event->evtQModifiers = short(s.modifiers | (s_down ? 0 : btnState));
}

void MacInput::mark(int key, bool down) // for those who look at the keyboard itself
{
    volatile Byte& at = global<Byte>(kKeyMap + unsigned(key) / 8);
    const Byte bit = Byte(1 << key % 8);
    at = down ? Byte(at | bit) : Byte(at & ~bit);
}

int MacInput::queued(short what)
{
    int n = 0, all = 0;

    for (auto q = reinterpret_cast<const EvQEl*>(LMGetEventQueue().qHead); q && all < 20;
         q = reinterpret_cast<const EvQEl*>(q->qLink), ++all)
    {
        n += what == 0 || q->evtQWhat == what;
    }

    return n;
}

} // namespace updraft::macos9
