// +--------------------------------------------------------------------------------------------------+
// | File:        Translations.h                                                                      |
// | Description: The setup windows' languages.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/Export.h"

#include <QString>

namespace updraft::setup_ui
{

// The setup windows' languages.
class UPDRAFT_SETUP_UI_EXPORT Translations
{
public:
    // Installs the texts for `language` ("de", "fr_CA", "es-ES"...; empty = the system's) into the application. False
    // when there are none: it stays English. Call it before a window is made.
    static bool install(const QString& language);
};

} // namespace updraft::setup_ui
