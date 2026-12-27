#include "RemoteInput.h"

#include "InputPost.h"
#include "Keyboard.h"

#include <InterfaceDefs.h>
#include <Message.h>
#include <View.h>
#include <add-ons/input_server/InputServerDevice.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>

status_t RemoteInput::Start(const char*, void*)
{
    if (m_port >= 0)
    {
        return B_OK;
    }

    m_port = create_port(64, updraft::desk::InputPost::kPort);

    if (m_port < 0)
    {
        return m_port;
    }

    m_thread = spawn_thread(&run, "updraft input", B_NORMAL_PRIORITY + 5, this);
    return m_thread < 0 ? m_thread : resume_thread(m_thread);
}

void RemoteInput::stop()
{
    if (m_port < 0)
    {
        return;
    }

    delete_port(m_port); // ends the thread
    status_t ended;
    wait_for_thread(m_thread, &ended);
    m_port = -1;
}

status_t RemoteInput::serve()
{
    for (;;)
    {
        updraft::desk::InputPost post;
        std::int32_t code = 0;
        const bigtime_t wait = m_repeat ? std::max<bigtime_t>(0, m_repeatAt - system_time()) : kLook;
        const ssize_t n = read_port_etc(m_port, &code, &post, sizeof post, B_RELATIVE_TIMEOUT, std::min(wait, kLook));

        if (n == B_INTERRUPTED)
        {
            continue;
        }

        if (n < 0 && n != B_TIMED_OUT && n != B_WOULD_BLOCK)
        {
            break; // the port is gone
        }

        if (n == ssize_t(sizeof post) && code == updraft::desk::InputPost::kCode)
        {
            take(post);
        }

        if (m_repeat && system_time() >= m_repeatAt)
        {
            again();
        }

        if (holds() && !alive(m_owner))
        {
            releaseAll();
        }
    }

    releaseAll();
    return B_OK;
}

bool RemoteInput::holds() const
{
    const std::uint8_t* s = m_keys.states();
    const auto matches = [](std::uint8_t b)
    {
        return b != 0;
    };

    return m_buttons || std::any_of(s, s + Keyboard::kStates, matches);
}

void RemoteInput::take(const updraft::desk::InputPost& p)
{
    if (p.owner != m_owner)
    {
        releaseAll();
    }

    m_owner = p.owner;

    switch (p.kind)
    {
    case updraft::desk::InputPost::Move:
        return move(p.x, p.y);
    case updraft::desk::InputPost::Button:
        return button(p.button, p.down != 0);
    case updraft::desk::InputPost::Scroll:
        return scroll(p.x, p.y);
    case updraft::desk::InputPost::Key:
        m_locks = p.locks & (B_CAPS_LOCK | B_NUM_LOCK | B_SCROLL_LOCK);
        return key(p.key, p.down != 0);
    case updraft::desk::InputPost::Text:
        return text(std::string(p.text, strnlen(p.text, sizeof p.text)));
    case updraft::desk::InputPost::ReleaseAll:
        return releaseAll();
    }
}

void RemoteInput::move(float x, float y)
{
    if (!(x >= 0 && x <= 1 && y >= 0 && y <= 1))
    {
        return;
    }

    BMessage* m = made(B_MOUSE_MOVED);
    m->AddInt32("buttons", std::int32_t(m_buttons));
    m->AddFloat("x", x);
    m->AddFloat("y", y);
    m->AddFloat("be:tablet_x", x);
    m->AddFloat("be:tablet_y", y);

    if (std::fabs(x - m_clickX) > 0.004f || std::fabs(y - m_clickY) > 0.004f)
    {
        m_clicks = 0;
    }

    m_x = x;
    m_y = y;
    send(m);
}

void RemoteInput::button(std::uint32_t bit, bool down)
{
    if (bit != 1 && bit != 2 && bit != 4 && bit != 8 && bit != 16)
    {
        return;
    }

    if (down == bool(m_buttons & bit))
    {
        return;
    }

    m_buttons = down ? m_buttons | bit : m_buttons & ~bit;
    BMessage* m = made(down ? B_MOUSE_DOWN : B_MOUSE_UP);

    if (down)
    {
        m_clicks = bit == m_lastButton && system_time() - m_clicked < kDoubleClick ? m_clicks + 1 : 1;
        m_lastButton = bit;
        m_clicked = system_time();
        m_clickX = m_x;
        m_clickY = m_y;
        m->AddInt32("clicks", m_clicks);
    }

    m->AddInt32("buttons", std::int32_t(m_buttons));
    m->AddInt32("modifiers", std::int32_t(modifiers()));
    m->AddInt32("x", 0);
    m->AddInt32("y", 0);
    send(m);
}

void RemoteInput::scroll(float dx, float dy)
{
    if (!std::isfinite(dx) || !std::isfinite(dy))
    {
        return;
    }

    BMessage* m = made(B_MOUSE_WHEEL_CHANGED);
    m->AddFloat("be:wheel_delta_x", std::clamp(dx, -100.0f, 100.0f));
    m->AddFloat("be:wheel_delta_y", std::clamp(dy, -100.0f, 100.0f));
    send(m);
}

void RemoteInput::key(std::int32_t code, bool down)
{
    if (code <= 0 || code >= Keyboard::kKeys || (!down && !m_keys.held(code)))
    {
        return;
    }

    const Map m;

    if (!m.map)
    {
        return;
    }

    const bool before = m_keys.held(code);
    const std::uint32_t old = m_keys.modifiers(*m.map, m_locks);
    m_keys.set(code, down);

    if (const std::uint32_t lock = Keyboard::lockOf(*m.map, std::uint32_t(code)))
    {
        if (down && !before)
        {
            m_locks ^= lock;
        }
    }

    const std::uint32_t now = m_keys.modifiers(*m.map, m_locks);
    if (now != old)
    {
        BMessage* c = made(B_MODIFIERS_CHANGED);
        c->AddInt32("modifiers", std::int32_t(now));
        c->AddInt32("be:old_modifiers", std::int32_t(old));
        c->AddData("states", B_UINT8_TYPE, m_keys.states(), Keyboard::kStates);
        send(c);
    }

    const bool shifts =
        Keyboard::modifierOf(*m.map, std::uint32_t(code)) || Keyboard::lockOf(*m.map, std::uint32_t(code));
    stroke(*m.map, m.texts, code, down, 0);

    if (down && !before && !shifts)
    {
        m_repeat = code;
        m_repeats = 0;
        m_repeatAt = system_time() + kRepeatAfter;
    }

    if (!down && m_repeat == code)
    {
        m_repeat = 0;
    }
}

void RemoteInput::stroke(const key_map& map, const char* texts, int code, bool down, int repeats)
{
    const std::uint32_t with = m_keys.modifiers(map, m_locks);
    const std::string writes = Keyboard::text(map, texts, code, with);
    const std::string raw = Keyboard::textAt(texts, map.normal_map[code]);
    BMessage* k =
        made(writes.empty() ? (down ? B_UNMAPPED_KEY_DOWN : B_UNMAPPED_KEY_UP) : (down ? B_KEY_DOWN : B_KEY_UP));
    k->AddInt32("key", code);
    k->AddInt32("modifiers", std::int32_t(with));
    k->AddData("states", B_UINT8_TYPE, m_keys.states(), Keyboard::kStates);

    for (const char c : writes)
    {
        k->AddInt8("byte", c);
    }

    if (!writes.empty())
    {
        k->AddString("bytes", writes.c_str());
    }

    if (!raw.empty())
    {
        k->AddInt32("raw_char", std::uint8_t(raw[0]) & 0x7f);
    }

    if (repeats)
    {
        k->AddInt32("be:key_repeat", repeats);
    }

    send(k);
}

void RemoteInput::again()
{
    m_repeatAt = system_time() + kRepeatEvery;

    const Map m;
    if (m.map)
    {
        stroke(*m.map, m.texts, m_repeat, true, ++m_repeats);
    }
}

void RemoteInput::text(const std::string& one)
{
    if (one.empty())
    {
        return;
    }

    const std::uint8_t none[Keyboard::kStates] = {};
    for (const bool down : { true, false })
    {
        BMessage* k = made(down ? B_KEY_DOWN : B_KEY_UP);
        k->AddInt32("key", 0);
        k->AddInt32("modifiers", 0);
        k->AddData("states", B_UINT8_TYPE, none, sizeof none);

        for (const char c : one)
        {
            k->AddInt8("byte", c);
        }

        k->AddString("bytes", one.c_str());
        k->AddInt32("raw_char", std::uint8_t(one[0]) < 0x80 ? one[0] : 0);
        send(k);
    }
}

void RemoteInput::releaseAll()
{
    m_repeat = 0;

    for (int k = Keyboard::kKeys - 1; k > 0; --k)
    {
        if (m_keys.held(k))
        {
            key(k, false);
        }
    }

    for (const std::uint32_t bit : { 1u, 2u, 4u, 8u, 16u })
    {
        if (m_buttons & bit)
        {
            button(bit, false);
        }
    }
}
