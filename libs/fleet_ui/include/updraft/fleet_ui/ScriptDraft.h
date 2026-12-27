// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptDraft.h                                                                       |
// | Description: What a script editor would lose in a crash.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QString>

namespace updraft::fleet_ui
{

// What a script editor would lose in a crash.
struct ScriptDraft
{
    // path "" = never saved
    QString text;
    QString interpreter;
    QString path;
    bool crlf = false;
    bool bom = false;
};

} // namespace updraft::fleet_ui
