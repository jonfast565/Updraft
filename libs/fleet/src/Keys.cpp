#include "updraft/fleet/Keys.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::fleet
{

namespace
{

struct Named
{
    const char* name;
    std::uint16_t usage;
};

// The first name of a usage is the one written back; the others are accepted when reading.
const Named kKeys[] =
{
    {
        "a",
        0x04
    },
    {
        "b",
        0x05
    },
    {
        "c",
        0x06
    },
    {
        "d",
        0x07
    },
    {
        "e",
        0x08
    },
    {
        "f",
        0x09
    },
    {
        "g",
        0x0A
    },
    {
        "h",
        0x0B
    },
    {
        "i",
        0x0C
    },
    {
        "j",
        0x0D
    },
    {
        "k",
        0x0E
    },
    {
        "l",
        0x0F
    },
    {
        "m",
        0x10
    },
    {
        "n",
        0x11
    },
    {
        "o",
        0x12
    },
    {
        "p",
        0x13
    },
    {
        "q",
        0x14
    },
    {
        "r",
        0x15
    },
    {
        "s",
        0x16
    },
    {
        "t",
        0x17
    },
    {
        "u",
        0x18
    },
    {
        "v",
        0x19
    },
    {
        "w",
        0x1A
    },
    {
        "x",
        0x1B
    },
    {
        "y",
        0x1C
    },
    {
        "z",
        0x1D
    },
    {
        "1",
        0x1E
    },
    {
        "2",
        0x1F
    },
    {
        "3",
        0x20
    },
    {
        "4",
        0x21
    },
    {
        "5",
        0x22
    },
    {
        "6",
        0x23
    },
    {
        "7",
        0x24
    },
    {
        "8",
        0x25
    },
    {
        "9",
        0x26
    },
    {
        "0",
        0x27
    },
    {
        "enter",
        0x28
    },
    {
        "return",
        0x28
    },
    {
        "escape",
        0x29
    },
    {
        "esc",
        0x29
    },
    {
        "backspace",
        0x2A
    },
    {
        "tab",
        0x2B
    },
    {
        "space",
        0x2C
    },
    {
        "minus",
        0x2D
    },
    {
        "equals",
        0x2E
    },
    {
        "leftbracket",
        0x2F
    },
    {
        "rightbracket",
        0x30
    },
    {
        "backslash",
        0x31
    },
    {
        "semicolon",
        0x33
    },
    {
        "quote",
        0x34
    },
    {
        "backquote",
        0x35
    },
    {
        "comma",
        0x36
    },
    {
        "period",
        0x37
    },
    {
        "slash",
        0x38
    },
    {
        "capslock",
        0x39
    },
    {
        "f1",
        0x3A
    },
    {
        "f2",
        0x3B
    },
    {
        "f3",
        0x3C
    },
    {
        "f4",
        0x3D
    },
    {
        "f5",
        0x3E
    },
    {
        "f6",
        0x3F
    },
    {
        "f7",
        0x40
    },
    {
        "f8",
        0x41
    },
    {
        "f9",
        0x42
    },
    {
        "f10",
        0x43
    },
    {
        "f11",
        0x44
    },
    {
        "f12",
        0x45
    },
    {
        "printscreen",
        0x46
    },
    {
        "scrolllock",
        0x47
    },
    {
        "pause",
        0x48
    },
    {
        "insert",
        0x49
    },
    {
        "home",
        0x4A
    },
    {
        "pageup",
        0x4B
    },
    {
        "delete",
        0x4C
    },
    {
        "end",
        0x4D
    },
    {
        "pagedown",
        0x4E
    },
    {
        "right",
        0x4F
    },
    {
        "left",
        0x50
    },
    {
        "down",
        0x51
    },
    {
        "up",
        0x52
    },
    {
        "numlock",
        0x53
    },
    {
        "kpdivide",
        0x54
    },
    {
        "kpmultiply",
        0x55
    },
    {
        "kpminus",
        0x56
    },
    {
        "kpplus",
        0x57
    },
    {
        "kpenter",
        0x58
    },
    {
        "kp1",
        0x59
    },
    {
        "kp2",
        0x5A
    },
    {
        "kp3",
        0x5B
    },
    {
        "kp4",
        0x5C
    },
    {
        "kp5",
        0x5D
    },
    {
        "kp6",
        0x5E
    },
    {
        "kp7",
        0x5F
    },
    {
        "kp8",
        0x60
    },
    {
        "kp9",
        0x61
    },
    {
        "kp0",
        0x62
    },
    {
        "kpperiod",
        0x63
    },
    {
        "iso",
        0x64
    },
    {
        "menu",
        0x65
    },
    {
        "ctrl",
        0xE0
    },
    {
        "control",
        0xE0
    },
    {
        "shift",
        0xE1
    },
    {
        "alt",
        0xE2
    },
    {
        "option",
        0xE2
    },
    {
        "meta",
        0xE3
    },
    {
        "cmd",
        0xE3
    },
    {
        "win",
        0xE3
    },
    {
        "super",
        0xE3
    },
    {
        "rightctrl",
        0xE4
    },
    {
        "rightshift",
        0xE5
    },
    {
        "rightalt",
        0xE6
    },
    {
        "altgr",
        0xE6
    },
    {
        "rightmeta",
        0xE7
    },
};

struct NamedButton
{
    const char* name;
    MouseButton button;
};

const NamedButton kButtons[] =
{
    {
        "left",
        MouseButton::Left
    },
    {
        "right",
        MouseButton::Right
    },
    {
        "middle",
        MouseButton::Middle
    },
    {
        "back",
        MouseButton::Back
    },
    {
        "forward",
        MouseButton::Forward
    }
};

} // namespace

std::optional<std::uint16_t> Keys::usage(std::string_view name)
{
    for (const Named& k : kKeys)
    {
        if (name == k.name)
        {
            return k.usage;
        }
    }

    return std::nullopt;
}

std::string Keys::name(std::uint16_t usage)
{
    for (const Named& k : kKeys)
    {
        if (usage == k.usage)
        {
            return k.name;
        }
    }

    return {};
}

std::vector<std::uint16_t> Keys::all()
{
    std::vector<std::uint16_t> out;

    for (const Named& k : kKeys)
    {
        if (out.empty() || out.back() != k.usage)
        {
            out.push_back(k.usage); // aliases follow their first name
        }
    }

    return out;
}

std::optional<MouseButton> Keys::button(std::string_view name)
{
    for (const NamedButton& b : kButtons)
    {
        if (name == b.name)
        {
            return b.button;
        }
    }

    return std::nullopt;
}

std::string Keys::buttonName(MouseButton b)
{
    for (const NamedButton& x : kButtons)
    {
        if (x.button == b)
        {
            return x.name;
        }
    }

    return {};
}

// Every part but the last must be a modifier, none twice; the last is any key.
std::optional<KeyCombo> KeyCombo::parse(std::string_view text)
{
    const std::vector<std::string> parts = base::Text::split(text, '+');
    KeyCombo c;
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        const auto u = Keys::usage(parts[i]);

        if (!u)
        {
            return std::nullopt;
        }

        if (std::find(c.modifiers.begin(), c.modifiers.end(), *u) != c.modifiers.end())
        {
            return std::nullopt;
        }

        if (i + 1 == parts.size())
        {
            c.key = *u;
            return c;
        }

        if (!Keys::modifier(*u))
        {
            return std::nullopt;
        }

        c.modifiers.push_back(*u);
    }

    return std::nullopt;
}

std::string KeyCombo::text() const
{
    std::string out;

    for (const std::uint16_t m : modifiers)
    {
        out += Keys::name(m) + "+";
    }

    return out + Keys::name(key);
}

} // namespace updraft::fleet
