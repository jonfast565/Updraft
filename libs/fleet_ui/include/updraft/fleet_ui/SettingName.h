#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/model/SettingsSchema.h"

#include <QString>

#include <string>

namespace updraft::fleet_ui {

// What a setting of SettingsSchema is called on the screen.
class UPDRAFT_FLEET_UI_EXPORT SettingName {
public:
    struct Words { QString section, name; };
    static Words of(const std::string &path);                                       // empty words = nobody gave it a name yet (a test looks)
    static QString value(const SettingsSchema::Entry &e, const base::Json &v);      // "On", "30 min", "" = not set
};

} // namespace updraft::fleet_ui
