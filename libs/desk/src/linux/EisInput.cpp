#include "EisInput.h"

#include "updraft/base/Text.h"

#include <libei.h>
#include <xkbcommon/xkbcommon.h>

#include <poll.h>
#include <sys/mman.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <thread>

namespace updraft::desk
{

namespace
{

constexpr int kShift = 42, kAltGr = 100; // evdev

// The compositor's keyboard layout, to find the key and modifiers that make a character.
class Layout
{
public:
    ~Layout()
    {
        if (m_map)
        {
            xkb_keymap_unref(m_map);
        }

        if (m_context)
        {
            xkb_context_unref(m_context);
        }
    }

    bool load(int fd, std::size_t size)
    {
        if (m_map)
        {
            xkb_keymap_unref(m_map);
        }

        m_map = nullptr;
        void* at = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);

        if (at == MAP_FAILED)
        {
            return false;
        }

        if (!m_context)
        {
            m_context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
        }

        const auto* text = static_cast<const char*>(at);
        m_map = xkb_keymap_new_from_buffer(m_context, text, strnlen(text, size), XKB_KEYMAP_FORMAT_TEXT_V1,
                                           XKB_KEYMAP_COMPILE_NO_FLAGS);
        munmap(at, size);
        return m_map != nullptr;
    }

    void setGroup(std::uint32_t group) { m_group = group; }

    struct Stroke
    {
        int key = 0;
        bool shift = false, altGr = false;
    };

    bool find(char32_t c, Stroke* out) const
    {
        if (!m_map)
        {
            return false;
        }

        const xkb_keysym_t want =
            c == '\n' ? xkb_keysym_t(XKB_KEY_Return) : xkb_utf32_to_keysym(c); // a line feed has a keysym of its own
        const auto bit = [this](const char* name)
        {
            const xkb_mod_index_t i = xkb_keymap_mod_get_index(m_map, name);
            return i == XKB_MOD_INVALID ? xkb_mod_mask_t(0) : xkb_mod_mask_t(1) << i;
        };

        const xkb_mod_mask_t shift = bit(XKB_MOD_NAME_SHIFT), third = bit("Mod5");
        for (xkb_keycode_t k = xkb_keymap_min_keycode(m_map);
             want != XKB_KEY_NoSymbol && k <= xkb_keymap_max_keycode(m_map); ++k)
        {
            const xkb_layout_index_t group = m_group < xkb_keymap_num_layouts_for_key(m_map, k) ? m_group : 0;
            const xkb_level_index_t levels = xkb_keymap_num_levels_for_key(m_map, k, group);
            for (xkb_level_index_t level = 0; level < levels; ++level)
            {
                const xkb_keysym_t* syms = nullptr;
                xkb_mod_mask_t masks[8];

                if (xkb_keymap_key_get_syms_by_level(m_map, k, group, level, &syms) != 1 ||
                    (syms[0] != want && xkb_keysym_to_utf32(syms[0]) != c))
                {
                    continue;
                }

                const std::size_t n = xkb_keymap_key_get_mods_for_level(m_map, k, group, level, masks, 8);
                for (std::size_t i = 0; i < n; ++i)
                {
                    if (masks[i] & ~(shift | third))
                    {
                        continue; // Caps Lock and the like
                    }

                    *out = { int(k) - 8, (masks[i] & shift) != 0, (masks[i] & third) != 0 };
                    return true;
                }
            }
        }

        return false;
    }

private:
    xkb_context* m_context = nullptr;
    xkb_keymap* m_map = nullptr;
    std::uint32_t m_group = 0;
};

} // namespace

struct EisInput::Impl
{
    ei* context = nullptr;
    std::mutex lock;
    ei_device *pointer = nullptr, *keyboard = nullptr, *buttons = nullptr, *wheel = nullptr;
    Layout layout;
    std::atomic<bool> on{ true }, lost{ false };
    std::uint32_t sequence = 0;
    std::thread thread;

    ~Impl()
    {
        on = false;

        if (thread.joinable())
        {
            thread.join();
        }

        for (ei_device** d : { &pointer, &keyboard, &buttons, &wheel })
        {
            drop(d);
        }

        if (context)
        {
            ei_unref(context);
        }
    }

    static void drop(ei_device** d)
    {
        if (*d)
        {
            ei_device_unref(*d);
        }

        *d = nullptr;
    }

    static void keep(ei_device** slot, ei_device* d)
    {
        if (*slot == d)
        {
            return;
        }

        drop(slot);
        *slot = ei_device_ref(d);
    }

    bool ready() const { return pointer && keyboard && buttons; }

    void run()
    {
        while (on && !lost)
        {
            pollfd p{ ei_get_fd(context), POLLIN, 0 };
            ::poll(&p, 1, 50);
            const std::lock_guard l(lock);
            ei_dispatch(context);

            while (ei_event* e = ei_get_event(context))
            {
                take(e);
                ei_event_unref(e);
            }
        }
    }

    void take(ei_event* e)
    {
        switch (ei_event_get_type(e))
        {
        case EI_EVENT_DISCONNECT:
            lost = true;
            break;
        case EI_EVENT_SEAT_ADDED:
            ei_seat_bind_capabilities(ei_event_get_seat(e), EI_DEVICE_CAP_POINTER_ABSOLUTE, EI_DEVICE_CAP_KEYBOARD,
                                      EI_DEVICE_CAP_BUTTON, EI_DEVICE_CAP_SCROLL, static_cast<void*>(nullptr));
            break;
        case EI_EVENT_DEVICE_RESUMED:
            resume(ei_event_get_device(e));
            break;
        case EI_EVENT_DEVICE_PAUSED:
        case EI_EVENT_DEVICE_REMOVED:
            for (ei_device** d : { &pointer, &keyboard, &buttons, &wheel })
            {
                if (*d == ei_event_get_device(e))
                {
                    drop(d);
                }
            }

            break;
        case EI_EVENT_KEYBOARD_MODIFIERS:
            layout.setGroup(ei_event_keyboard_get_xkb_group(e));
            break;
        default:
            break;
        }
    }

    void resume(ei_device* d)
    {
        if (ei_device_has_capability(d, EI_DEVICE_CAP_POINTER_ABSOLUTE))
        {
            keep(&pointer, d);
        }

        if (ei_device_has_capability(d, EI_DEVICE_CAP_BUTTON))
        {
            keep(&buttons, d);
        }

        if (ei_device_has_capability(d, EI_DEVICE_CAP_SCROLL))
        {
            keep(&wheel, d);
        }

        if (ei_device_has_capability(d, EI_DEVICE_CAP_KEYBOARD))
        {
            keep(&keyboard, d);

            ei_keymap* k = ei_device_keyboard_get_keymap(d);
            if (k && ei_keymap_get_type(k) == EI_KEYMAP_TYPE_XKB)
            {
                layout.load(ei_keymap_get_fd(k), ei_keymap_get_size(k));
            }
        }

        ei_device_start_emulating(d, ++sequence);
    }

    void frame(ei_device* d) { ei_device_frame(d, ei_now(context)); }

    static bool missing(std::string* err)
    {
        *err = "the desktop does not take this input now";
        return false;
    }

    bool press(int code, bool down)
    {
        ei_device_keyboard_key(keyboard, std::uint32_t(code), down);
        frame(keyboard);
        return true;
    }
};

EisInput::EisInput(std::unique_ptr<Impl> impl)
    : d(std::move(impl))
{}

EisInput::~EisInput() = default;

std::unique_ptr<EisInput> EisInput::connect(Fd fd, std::string* err)
{
    auto d = std::make_unique<Impl>();
    d->context = ei_new_sender(nullptr);

    if (!d->context)
    {
        *err = "libei does not start";
        return nullptr;
    }

    ei_configure_name(d->context, "Updraft");

    if (ei_setup_backend_fd(d->context, fd.release()) != 0)
    {
        *err = "the desktop's input connection does not work";
        return nullptr;
    }

    d->thread = std::thread(
        [p = d.get()]
        {
            p->run();
        });

    for (int i = 0; i < 100 && !d->lost; ++i)
    {
        {
            const std::lock_guard l(d->lock);

            if (d->ready())
            {
                return std::unique_ptr<EisInput>(new EisInput(std::move(d)));
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    *err = "the desktop offered no mouse and keyboard to control";
    return nullptr;
}

// The device's region with the stream's mapping id is the same screen; without ids, the one at the same place.
bool EisInput::move(const PortalStream& s, double x, double y, std::string* err)
{
    const std::lock_guard l(d->lock);

    if (!d->pointer)
    {
        return Impl::missing(err);
    }

    ei_region* best = nullptr;

    for (std::size_t i = 0;; ++i)
    {
        ei_region* r = ei_device_get_region(d->pointer, i);

        if (!r)
        {
            break;
        }

        const char* id = ei_region_get_mapping_id(r);
        const bool same =
            id && !s.mapping.empty() ? s.mapping == id : ei_region_get_x(r) == s.x && ei_region_get_y(r) == s.y;
        if (same)
        {
            best = r;
        }
    }

    if (!best)
    {
        *err = "the desktop does not say where this screen is";
        return false;
    }

    const double w = ei_region_get_width(best), h = ei_region_get_height(best);
    ei_device_pointer_motion_absolute(d->pointer, ei_region_get_x(best) + std::clamp(x * w, 0.0, std::max(0.0, w - 1)),
                                      ei_region_get_y(best) + std::clamp(y * h, 0.0, std::max(0.0, h - 1)));
    d->frame(d->pointer);
    return true;
}

bool EisInput::button(int code, bool down, std::string* err)
{
    const std::lock_guard l(d->lock);

    if (!d->buttons)
    {
        return Impl::missing(err);
    }

    ei_device_button_button(d->buttons, std::uint32_t(code), down);
    d->frame(d->buttons);
    return true;
}

bool EisInput::key(int code, bool down, std::string* err)
{
    const std::lock_guard l(d->lock);
    return d->keyboard ? d->press(code, down) : Impl::missing(err);
}

bool EisInput::scroll(int right, int down, std::string* err)
{
    const std::lock_guard l(d->lock);

    if (!d->wheel)
    {
        return Impl::missing(err);
    }

    ei_device_scroll_discrete(d->wheel, right * 120, down * 120);
    d->frame(d->wheel);
    return true;
}

bool EisInput::type(const std::string& utf8, std::string* err)
{
    const std::lock_guard l(d->lock);

    if (!d->keyboard)
    {
        return Impl::missing(err);
    }

    std::vector<Layout::Stroke> strokes;

    const std::u16string units = base::Text::toUtf16(utf8);
    for (std::size_t i = 0; i < units.size(); ++i)
    {
        char32_t c = units[i];

        if (c >= 0xD800 && c < 0xDC00 && i + 1 < units.size())
        {
            c = 0x10000 + ((c - 0xD800) << 10) + (units[++i] - 0xDC00);
        }

        Layout::Stroke s;

        if (!d->layout.find(c, &s))
        {
            *err = "the keyboard layout here has no key for a character of this text";
            return false;
        }

        strokes.push_back(s);
    }

    for (const Layout::Stroke& s : strokes)
    {
        if (s.shift)
        {
            d->press(kShift, true);
        }

        if (s.altGr)
        {
            d->press(kAltGr, true);
        }

        d->press(s.key, true);
        d->press(s.key, false);

        if (s.altGr)
        {
            d->press(kAltGr, false);
        }

        if (s.shift)
        {
            d->press(kShift, false);
        }
    }

    return true;
}

} // namespace updraft::desk
