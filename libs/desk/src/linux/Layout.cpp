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

    const xkb_keysym_t symbol =
        c == '\n' ? xkb_keysym_t(XKB_KEY_Return) : xkb_utf32_to_keysym(c); // a line feed has a keysym of its own

    const auto bit = [this](const char* name)
    {
        const xkb_mod_index_t result = xkb_keymap_mod_get_index(m_map, name);

        return result == XKB_MOD_INVALID ? xkb_mod_mask_t(0) : xkb_mod_mask_t(1) << result;
    };

    const Wanted wanted
    {
        c,
        symbol,
        bit(XKB_MOD_NAME_SHIFT),
        bit("Mod5")
    };

    for (xkb_keycode_t key = xkb_keymap_min_keycode(m_map);
         symbol != XKB_KEY_NoSymbol && key <= xkb_keymap_max_keycode(m_map); ++key)
    {
        if (findOnKey(key, wanted, out))
        {
            return true;
        }
    }

    return false;
}

bool Layout::findOnKey(xkb_keycode_t key, const Wanted& wanted, Stroke* out) const
{
    const xkb_level_index_t levels = xkb_keymap_num_levels_for_key(m_map, key, groupOf(key));
    for (xkb_level_index_t level = 0; level < levels; ++level)
    {
        if (makes(key, level, wanted) && holdable(key, level, wanted, out))
        {
            return true;
        }
    }

    return false;
}

xkb_layout_index_t Layout::groupOf(xkb_keycode_t key) const
{
    return m_group < xkb_keymap_num_layouts_for_key(m_map, key) ? m_group : 0;
}

bool Layout::makes(xkb_keycode_t key, xkb_level_index_t level, const Wanted& wanted) const
{
    const xkb_keysym_t* symbols = nullptr;

    return xkb_keymap_key_get_syms_by_level(m_map, key, groupOf(key), level, &symbols) == 1 &&
           (symbols[0] == wanted.symbol || xkb_keysym_to_utf32(symbols[0]) == wanted.character);
}

bool Layout::holdable(xkb_keycode_t key, xkb_level_index_t level, const Wanted& wanted, Stroke* out) const
{
    xkb_mod_mask_t masks[8];
    const std::size_t count = xkb_keymap_key_get_mods_for_level(m_map, key, groupOf(key), level, masks, 8);
    for (std::size_t i = 0; i < count; ++i)
    {
        if (masks[i] & ~(wanted.shift | wanted.third))
        {
            continue; // Caps Lock and the like
        }

        *out = { int(key) - 8, (masks[i] & wanted.shift) != 0, (masks[i] & wanted.third) != 0 };

        return true;
    }

    return false;
}

} // namespace updraft::desk
