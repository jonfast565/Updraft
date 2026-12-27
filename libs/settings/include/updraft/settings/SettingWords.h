// +--------------------------------------------------------------------------------------------------+
// | File:        SettingWords.h                                                                      |
// | Description: What a setting and its values are called on the screen, in every window that shows  |
// |              one.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/SettingsSchema.h"
#include "updraft/settings/Export.h"

#include <string>
#include <vector>

namespace updraft::settings
{

// What a setting and its values are called on the screen, in every window that shows one.
class UPDRAFT_SETTINGS_EXPORT SettingWords
{
public:
    struct Words
    {
        std::string section;
        std::string name;
    };

    static Words of(const std::string& path);          // empty: nobody gave it a name yet (a test looks)
    static const std::vector<std::string>& sections(); // in the order a window shows them
    static std::string value(const SettingsSchema::Entry& e, const base::Json& v); // "On", "30", "" = not set
    static std::string choice(const std::string& path,
                              const std::string& value); // "Ask first" for install_mode's "ask"
    // One line for a list: the value above, or what the parts of a setting with parts come to. `shown`: without secrets
    // (LocalSettings::shown).
    static std::string line(const SettingsSchema::Entry& e, const base::Json& shown);
};

} // namespace updraft::settings
