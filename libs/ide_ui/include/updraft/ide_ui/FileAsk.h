// +--------------------------------------------------------------------------------------------------+
// | File:        FileAsk.h                                                                           |
// | Description: Asks for a script or a folder in the system's own dialog.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ide_ui/Export.h"

#include <QString>

#include <functional>

namespace updraft::ide_ui
{

// Asks for a script or a folder in the system's own dialog. Tests answer for the person.
class UPDRAFT_IDE_UI_EXPORT FileAsk
{
public:
    enum class For
    {
        Open,
        Save,
        Folder
    };
    using Ask = std::function<QString(For what, const QString& title, const QString& from)>; // "" = cancelled
    static Ask native();
};

} // namespace updraft::ide_ui
