// +--------------------------------------------------------------------------------------------------+
// | File:        Layout.h                                                                            |
// | Description: The compositor's keyboard layout, to find the key and modifiers that make a         |
// |              character.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <libei.h>
#include <xkbcommon/xkbcommon.h>
#include <poll.h>
#include <sys/mman.h>
#include <cstring>
#include <cstddef>
#include <cstdint>

namespace updraft::desk
{

// The compositor's keyboard layout, to find the key and modifiers that make a character.
class Layout
{
public:
    ~Layout();

    bool load(int fd, std::size_t size);

    void setGroup(std::uint32_t group) { m_group = group; }

    struct Stroke
    {
        int key = 0;
        bool shift = false;
        bool altGr = false;
    };

    bool find(char32_t c, Stroke* out) const;

private:
    struct Wanted
    {
        char32_t character;
        xkb_keysym_t symbol;
        // the modifiers that may be held for it
        xkb_mod_mask_t shift;
        xkb_mod_mask_t third;
    };

    bool findOnKey(xkb_keycode_t key, const Wanted& wanted, Stroke* out) const;
    xkb_layout_index_t groupOf(xkb_keycode_t key) const;
    bool makes(xkb_keycode_t key, xkb_level_index_t level, const Wanted& wanted) const;
    bool holdable(xkb_keycode_t key, xkb_level_index_t level, const Wanted& wanted, Stroke* out) const;

    xkb_context* m_context = nullptr;
    xkb_keymap* m_map = nullptr;
    std::uint32_t m_group = 0;
};

} // namespace updraft::desk
