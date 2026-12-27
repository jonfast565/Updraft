// +--------------------------------------------------------------------------------------------------+
// | File:        PathPicker.h                                                                        |
// | Description: Asks for a file or a folder in the system's own dialog.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/packager_ui/Export.h"

#include <QString>

#include <functional>

namespace updraft::packager_ui
{

// Asks for a file or a folder in the system's own dialog. Tests answer for the person.
class UPDRAFT_PACKAGER_UI_EXPORT PathPicker
{
public:
    enum class For
    {
        File,
        Folder
    };
    using Ask = std::function<QString(For what, const QString& title, const QString& from)>; // "" = cancelled
    static Ask native();
};

} // namespace updraft::packager_ui
