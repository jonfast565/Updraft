#include "updraft/session_ui/DeskKeys.h"

#include "updraft/desk/KeyMap.h"
#include "updraft/fleet/Keys.h"

#include <QHash>

namespace updraft::fleet_ui
{

using fleet::Keys;

// The names cover what a layout may move about only roughly, so they are the second choice.
std::optional<std::uint16_t> DeskKeys::byName(int qtKey, bool keypad)
{
    if (qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z)
    {
        return std::uint16_t(0x04 + qtKey - Qt::Key_A);
    }

    if (keypad && qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9)
    {
        return std::uint16_t(qtKey == Qt::Key_0 ? 0x62 : 0x59 + qtKey - Qt::Key_1);
    }

    if (qtKey >= Qt::Key_1 && qtKey <= Qt::Key_9)
    {
        return std::uint16_t(0x1E + qtKey - Qt::Key_1);
    }

    if (qtKey >= Qt::Key_F1 && qtKey <= Qt::Key_F12)
    {
        return std::uint16_t(0x3A + qtKey - Qt::Key_F1);
    }

    return named(qtKey);
}

std::optional<std::uint16_t> DeskKeys::named(int qtKey)
{
#ifdef Q_OS_MACOS
    // Qt calls the Command key Control here
    constexpr std::uint16_t kControlKey = Keys::kMeta;
    constexpr std::uint16_t kMetaKey = Keys::kCtrl;
#else
    constexpr std::uint16_t kControlKey = Keys::kCtrl;
    constexpr std::uint16_t kMetaKey = Keys::kMeta;
#endif

    static const QHash<int, std::uint16_t> names
    {
        {
            Qt::Key_0,
            0x27
        },
        {
            Qt::Key_Return,
            0x28
        },
        {
            Qt::Key_Enter,
            0x58
        },
        {
            Qt::Key_Escape,
            0x29
        },
        {
            Qt::Key_Backspace,
            0x2A
        },
        {
            Qt::Key_Tab,
            0x2B
        },
        {
            Qt::Key_Backtab,
            0x2B
        },
        {
            Qt::Key_Space,
            0x2C
        },
        {
            Qt::Key_Minus,
            0x2D
        },
        {
            Qt::Key_Equal,
            0x2E
        },
        {
            Qt::Key_BracketLeft,
            0x2F
        },
        {
            Qt::Key_BracketRight,
            0x30
        },
        {
            Qt::Key_Backslash,
            0x31
        },
        {
            Qt::Key_Semicolon,
            0x33
        },
        {
            Qt::Key_Apostrophe,
            0x34
        },
        {
            Qt::Key_QuoteLeft,
            0x35
        },
        {
            Qt::Key_Comma,
            0x36
        },
        {
            Qt::Key_Period,
            0x37
        },
        {
            Qt::Key_Slash,
            0x38
        },
        {
            Qt::Key_CapsLock,
            0x39
        },
        {
            Qt::Key_Print,
            0x46
        },
        {
            Qt::Key_ScrollLock,
            0x47
        },
        {
            Qt::Key_Pause,
            0x48
        },
        {
            Qt::Key_Insert,
            0x49
        },
        {
            Qt::Key_Home,
            0x4A
        },
        {
            Qt::Key_PageUp,
            0x4B
        },
        {
            Qt::Key_Delete,
            0x4C
        },
        {
            Qt::Key_End,
            0x4D
        },
        {
            Qt::Key_PageDown,
            0x4E
        },
        {
            Qt::Key_Right,
            0x4F
        },
        {
            Qt::Key_Left,
            0x50
        },
        {
            Qt::Key_Down,
            0x51
        },
        {
            Qt::Key_Up,
            0x52
        },
        {
            Qt::Key_NumLock,
            0x53
        },
        {
            Qt::Key_Menu,
            0x65
        },
        {
            Qt::Key_Control,
            kControlKey
        },
        {
            Qt::Key_Shift,
            Keys::kShift
        },
        {
            Qt::Key_Alt,
            Keys::kAlt
        },
        {
            Qt::Key_AltGr,
            Keys::kRightAlt
        },
        {
            Qt::Key_Meta,
            kMetaKey
        }
    };

    const auto it = names.find(qtKey);

    return it == names.end() ? std::nullopt : std::optional<std::uint16_t>(*it);
}

std::optional<std::uint16_t> DeskKeys::usage(const QKeyEvent& e)
{
    std::optional<std::uint16_t> at;

    if (e.nativeScanCode() != 0)
    {
#if defined(Q_OS_MACOS)
        at = desk::KeyMap::fromMac(e.nativeVirtualKey());
#elif defined(Q_OS_WIN)
        at = desk::KeyMap::fromWindowsScan(e.nativeScanCode());
#else
        if (e.nativeScanCode() > 8)
        {
            at = desk::KeyMap::fromEvdev(e.nativeScanCode() - 8);
        }
#endif
    }

    return at ? at : byName(e.key(), e.modifiers().testFlag(Qt::KeypadModifier));
}

} // namespace updraft::fleet_ui
