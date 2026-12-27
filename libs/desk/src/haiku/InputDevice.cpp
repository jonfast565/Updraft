// A device for Haiku's input_server that has no hardware: it takes what the person at the other end typed and clicked from a port and
// hands it on as a keyboard and a tablet would. It believes nothing: every value is checked, and what is held down is let go of when the program that sent it ends.
#include "InputPost.h"

#include <InterfaceDefs.h>
#include <Message.h>
#include <View.h>
#include <add-ons/input_server/InputServerDevice.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>

namespace
{

using updraft::desk::InputPost;

class Keyboard
{
public:
    static constexpr int kKeys = 128;

    struct Stroke
    {
        std::uint32_t what;
        std::int32_t key;
        std::uint32_t modifiers;
        std::string text;
        std::int32_t raw;
    };

    bool held(int key) const { return m_states[key >> 3] & (1 << (7 - (key & 7))); }

    const std::uint8_t* states() const { return m_states; }

    static constexpr std::size_t kStates = 16;

    void set(int key, bool down)
    {
        const std::uint8_t bit = std::uint8_t(1 << (7 - (key & 7)));
        m_states[key >> 3] = std::uint8_t(down ? m_states[key >> 3] | bit : m_states[key >> 3] & ~bit);
    }

    // The keys that shift are the ones the person's own keyboard layout says; Haiku lets them be exchanged.
    static std::uint32_t modifierOf(const key_map& m, std::uint32_t key)
    {
        const struct
        {
            std::uint32_t at, means;
        } all[] =
        {
            { m.left_shift_key, B_SHIFT_KEY | B_LEFT_SHIFT_KEY },
            { m.right_shift_key, B_SHIFT_KEY | B_RIGHT_SHIFT_KEY },
            { m.left_control_key, B_CONTROL_KEY | B_LEFT_CONTROL_KEY },
            { m.right_control_key, B_CONTROL_KEY | B_RIGHT_CONTROL_KEY },
            { m.left_command_key, B_COMMAND_KEY | B_LEFT_COMMAND_KEY },
            { m.right_command_key, B_COMMAND_KEY | B_RIGHT_COMMAND_KEY },
            { m.left_option_key, B_OPTION_KEY | B_LEFT_OPTION_KEY },
            { m.right_option_key, B_OPTION_KEY | B_RIGHT_OPTION_KEY },
            { m.menu_key, B_MENU_KEY }
        };

        for (const auto& one : all)
        {
            if (one.at && one.at == key)
            {
                return one.means;
            }
        }

        return 0;
    }

    static std::uint32_t lockOf(const key_map& m, std::uint32_t key)
    {
        return key == m.caps_key     ? B_CAPS_LOCK
               : key == m.num_key    ? B_NUM_LOCK
               : key == m.scroll_key ? B_SCROLL_LOCK
                                     : 0;
    }

    std::uint32_t modifiers(const key_map& m, std::uint32_t locks) const
    {
        std::uint32_t all = locks;

        for (int k = 0; k < kKeys; ++k)
        {
            if (held(k))
            {
                all |= modifierOf(m, std::uint32_t(k));
            }
        }

        return all;
    }

    // What the key writes: `at` is a place in `texts`, where a length comes before the bytes.
    static std::string textAt(const char* texts, std::int32_t at)
    {
        const int length = at >= 0 && texts ? std::uint8_t(texts[at]) : 0;
        return length > 0 && length <= 8 ? std::string(texts + at + 1, std::size_t(length)) : std::string();
    }

    static std::string text(const key_map& m, const char* texts, int key, std::uint32_t modifiers)
    {
        const bool keypad = (key >= 0x37 && key <= 0x39) || (key >= 0x48 && key <= 0x4a) ||
                            (key >= 0x58 && key <= 0x5a) || key == 0x64 || key == 0x65;
        if (keypad && (modifiers & B_NUM_LOCK))
        {
            modifiers ^= B_SHIFT_KEY;
        }

        return textAt(texts, mapFor(m, modifiers)[key]);
    }

private:
    static const std::int32_t* mapFor(const key_map& m, std::uint32_t modifiers)
    {
        if (modifiers & B_CONTROL_KEY)
        {
            return m.control_map;
        }

        const bool shift = modifiers & B_SHIFT_KEY, caps = modifiers & B_CAPS_LOCK;

        if (modifiers & B_OPTION_KEY)
        {
            return shift && caps ? m.option_caps_shift_map
                   : caps        ? m.option_caps_map
                   : shift       ? m.option_shift_map
                                 : m.option_map;
        }

        return shift && caps ? m.caps_shift_map : caps ? m.caps_map : shift ? m.shift_map : m.normal_map;
    }

    std::uint8_t m_states[kStates] = {};
};

class RemoteInput final : public BInputServerDevice
{
public:
    ~RemoteInput() override { stop(); }

    status_t InitCheck() override
    {
        static char name[] = "Updraft remote control";
        static input_device_ref device = { name, B_UNDEFINED_DEVICE, nullptr };
        static input_device_ref* all[] = { &device, nullptr };
        return RegisterDevices(all);
    }

    status_t Start(const char*, void*) override
    {
        if (m_port >= 0)
        {
            return B_OK;
        }

        m_port = create_port(64, InputPost::kPort);

        if (m_port < 0)
        {
            return m_port;
        }

        m_thread = spawn_thread(&run, "updraft input", B_NORMAL_PRIORITY + 5, this);
        return m_thread < 0 ? m_thread : resume_thread(m_thread);
    }

    status_t Stop(const char*, void*) override
    {
        stop();
        return B_OK;
    }

private:
    static constexpr bigtime_t kRepeatAfter = 400000, kRepeatEvery = 35000, kLook = 500000, kDoubleClick = 500000;

    void stop()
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

    static status_t run(void* self) { return static_cast<RemoteInput*>(self)->serve(); }

    status_t serve()
    {
        for (;;)
        {
            InputPost post;
            std::int32_t code = 0;
            const bigtime_t wait = m_repeat ? std::max<bigtime_t>(0, m_repeatAt - system_time()) : kLook;
            const ssize_t n =
                read_port_etc(m_port, &code, &post, sizeof post, B_RELATIVE_TIMEOUT, std::min(wait, kLook));

            if (n == B_INTERRUPTED)
            {
                continue;
            }

            if (n < 0 && n != B_TIMED_OUT && n != B_WOULD_BLOCK)
            {
                break; // the port is gone
            }

            if (n == ssize_t(sizeof post) && code == InputPost::kCode)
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

    static bool alive(team_id team)
    {
        team_info info;
        return get_team_info(team, &info) == B_OK;
    }

    bool holds() const
    {
        const std::uint8_t* s = m_keys.states();
        return m_buttons || std::any_of(s, s + Keyboard::kStates,
                                        [](std::uint8_t b)
                                        {
                                            return b != 0;
                                        });
    }

    void take(const InputPost& p)
    {
        if (p.owner != m_owner)
        {
            releaseAll();
        }

        m_owner = p.owner;

        switch (p.kind)
        {
        case InputPost::Move:
            return move(p.x, p.y);
        case InputPost::Button:
            return button(p.button, p.down != 0);
        case InputPost::Scroll:
            return scroll(p.x, p.y);
        case InputPost::Key:
            m_locks = p.locks & (B_CAPS_LOCK | B_NUM_LOCK | B_SCROLL_LOCK);
            return key(p.key, p.down != 0);
        case InputPost::Text:
            return text(std::string(p.text, strnlen(p.text, sizeof p.text)));
        case InputPost::ReleaseAll:
            return releaseAll();
        }
    }

    BMessage* made(std::uint32_t what) const
    {
        auto* m = new BMessage(what);
        m->AddInt64("when", system_time());
        return m;
    }

    void send(BMessage* m)
    {
        if (EnqueueMessage(m) != B_OK)
        {
            delete m;
        }
    }

    // ---- mouse: 0, 0 is "as far as where it is", a number with a point is a part of the screen, as from a tablet
    void move(float x, float y)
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

    void button(std::uint32_t bit, bool down)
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

    void scroll(float dx, float dy)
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

    // ---- keyboard
    struct Map
    {
        key_map* map = nullptr;
        char* texts = nullptr;

        Map() { get_key_map(&map, &texts); }

        ~Map()
        {
            std::free(map);
            std::free(texts);
        }

        Map(const Map&) = delete;
        Map& operator=(const Map&) = delete;
    };

    std::uint32_t modifiers() const
    {
        const Map m;
        return m.map ? m_keys.modifiers(*m.map, m_locks) : m_locks;
    }

    void key(std::int32_t code, bool down)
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

    void stroke(const key_map& map, const char* texts, int code, bool down, int repeats)
    {
        const std::uint32_t with = m_keys.modifiers(map, m_locks);
        const std::string writes = Keyboard::text(map, texts, code, with),
                          raw = Keyboard::textAt(texts, map.normal_map[code]);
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

    void again()
    {
        m_repeatAt = system_time() + kRepeatEvery;

        const Map m;
        if (m.map)
        {
            stroke(*m.map, m.texts, m_repeat, true, ++m_repeats);
        }
    }

    // A character of no key: a key without a number that writes it.
    void text(const std::string& one)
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

    void releaseAll()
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

    port_id m_port = -1;
    thread_id m_thread = -1;
    team_id m_owner = -1;
    Keyboard m_keys;
    std::uint32_t m_locks = 0, m_buttons = 0, m_lastButton = 0;
    std::int32_t m_clicks = 0, m_repeat = 0, m_repeats = 0;
    bigtime_t m_clicked = 0, m_repeatAt = 0;
    float m_x = 0, m_y = 0, m_clickX = 0, m_clickY = 0;
};

} // namespace

extern "C" __attribute__((visibility("default"))) BInputServerDevice* instantiate_input_device()
{
    return new RemoteInput;
}
