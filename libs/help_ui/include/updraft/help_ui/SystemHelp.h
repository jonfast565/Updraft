// +--------------------------------------------------------------------------------------------------+
// | File:        SystemHelp.h                                                                        |
// | Description: The system's own viewer for help: Tips with our Help Book on a Mac, HTML Help with  |
// |              Updraft.chm on Windows.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/help_ui/Export.h"

#include <QString>

namespace updraft::help_ui
{

// The system's own viewer for help: Tips with our Help Book on a Mac, HTML Help with Updraft.chm on Windows. Linux has
// none.
class UPDRAFT_HELP_UI_EXPORT SystemHelp
{
public:
    static bool open(const QString& topic); // false: there is no book for it here, or it can't be shown
};

} // namespace updraft::help_ui
