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
    xkb_context* m_context = nullptr;
    xkb_keymap* m_map = nullptr;
    std::uint32_t m_group = 0;
};

} // namespace updraft::desk
