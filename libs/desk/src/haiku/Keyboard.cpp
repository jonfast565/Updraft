#include "Keyboard.h"

#include <InterfaceDefs.h>
#include <Message.h>
#include <View.h>
#include <add-ons/input_server/InputServerDevice.h>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <cstdint>

std::uint32_t Keyboard::modifierOf(const key_map& m, std::uint32_t key)
{
    const struct
    {
        std::uint32_t at;
        std::uint32_t means;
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

std::uint32_t Keyboard::modifiers(const key_map& m, std::uint32_t locks) const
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

std::string Keyboard::text(const key_map& m, const char* texts, int key, std::uint32_t modifiers)
{
    const bool keypad = (key >= 0x37 && key <= 0x39) || (key >= 0x48 && key <= 0x4a) || (key >= 0x58 && key <= 0x5a) ||
                        key == 0x64 || key == 0x65;
    if (keypad && (modifiers & B_NUM_LOCK))
    {
        modifiers ^= B_SHIFT_KEY;
    }

    return textAt(texts, mapFor(m, modifiers)[key]);
}

const std::int32_t* Keyboard::mapFor(const key_map& m, std::uint32_t modifiers)
{
    if (modifiers & B_CONTROL_KEY)
    {
        return m.control_map;
    }

    const bool shift = modifiers & B_SHIFT_KEY;
    const bool caps = modifiers & B_CAPS_LOCK;

    if (modifiers & B_OPTION_KEY)
    {
        return shift && caps ? m.option_caps_shift_map
               : caps        ? m.option_caps_map
               : shift       ? m.option_shift_map
                             : m.option_map;
    }

    return shift && caps ? m.caps_shift_map : caps ? m.caps_map : shift ? m.shift_map : m.normal_map;
}
