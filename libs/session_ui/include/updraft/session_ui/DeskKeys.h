// +--------------------------------------------------------------------------------------------------+
// | File:        DeskKeys.h                                                                          |
// | Description: Which key was pressed, as a USB HID usage: by its place on the keyboard where the   |
// |              platform says, else by its name.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/session_ui/Export.h"

#include <QKeyEvent>
#include <QtQml/qqmlregistration.h>
#include <optional>
#include <cstdint>

namespace updraft::fleet_ui
{

// Which key was pressed, as a USB HID usage: by its place on the keyboard where the platform says, else by its name.
class UPDRAFT_SESSION_UI_EXPORT DeskKeys
{
public:
    static std::optional<std::uint16_t> usage(const QKeyEvent& e);
    static std::optional<std::uint16_t> byName(int qtKey, bool keypad);

private:
    static std::optional<std::uint16_t> named(int qtKey); // neither a letter, a digit nor F1 to F12
};

} // namespace updraft::fleet_ui
