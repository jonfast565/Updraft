#include "Layout.h"

#include <dbus/dbus.h>
#include <libei.h>
#include <xkbcommon/xkbcommon.h>
#include <poll.h>
#include <sys/mman.h>
#include <cstring>
#include <cstddef>

namespace updraft::desk
{

Layout::~Layout()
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

bool Layout::load(int fd, std::size_t size)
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

bool Layout::find(char32_t c, Stroke* out) const
{
    if (!m_map)
    {
        return false;
    }

    const xkb_keysym_t want =
        c == '\n' ? xkb_keysym_t(XKB_KEY_Return) : xkb_utf32_to_keysym(c); // a line feed has a keysym of its own
    const auto bit = [this](const char* name)
    {
        const xkb_mod_index_t result = xkb_keymap_mod_get_index(m_map, name);
        return result == XKB_MOD_INVALID ? xkb_mod_mask_t(0) : xkb_mod_mask_t(1) << result;
    };

    const xkb_mod_mask_t shift = bit(XKB_MOD_NAME_SHIFT);
    const xkb_mod_mask_t third = bit("Mod5");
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

} // namespace updraft::desk
