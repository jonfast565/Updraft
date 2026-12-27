// +--------------------------------------------------------------------------------------------------+
// | File:        SettingName.h                                                                       |
// | Description: settings::SettingWords for windows made with Qt.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/SettingsSchema.h"
#include "updraft/settings_ui/Export.h"

#include <QString>

#include <string>

namespace updraft::settings_ui
{

// settings::SettingWords for windows made with Qt.
class UPDRAFT_SETTINGS_UI_EXPORT SettingName
{
public:
    struct Words
    {
        QString section;
        QString name;
    };

    static Words of(const std::string& path); // empty words = nobody gave it a name yet (a test looks)
    static QString value(const SettingsSchema::Entry& e, const base::Json& v); // "On", "30", "" = not set
};

} // namespace updraft::settings_ui
