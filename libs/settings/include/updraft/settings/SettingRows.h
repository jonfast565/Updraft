#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/MachineSettings.h"
#include "updraft/model/SystemReport.h"
#include "updraft/settings/Export.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::settings {

// One setting as a window shows it. No value here is a secret (LocalSettings::shown).
struct UPDRAFT_SETTINGS_EXPORT SettingRow {
    enum class Source { Default, Here, Fleet, Kept };     // Kept: the fleet may not change it
    std::string path;
    Source source = Source::Default;
    base::Json value;                      // in force; null = nothing is set, and there is nothing to say about it
    base::Json own, fleet;                 // what the machine's own file has, and what the fleet would have; null = nothing
    std::string lock;                      // the lock that keeps it: the setting itself, a group of them, or "*"
    SystemReport::States system;           // for what the operating system is to have: how it stands
};

// All settings of one agent, for whoever sits at the computer.
struct UPDRAFT_SETTINGS_EXPORT SettingRows {
    // What the agent does with a setting: from the configuration it works with, in the form the file has. Null = it has none.
    using InForce = std::function<base::Json(const std::string &path)>;

    std::string version;                   // OwnSettings::version, for the edit
    std::vector<SettingRow> rows;

    static SettingRows of(const base::Json &own, const SettingsKeeper &fleet, const std::vector<std::string> &paths, const InForce &inForce);
    const SettingRow *find(std::string_view path) const;
    static const char *sourceName(SettingRow::Source s);          // "default", "here", "fleet", "kept"

    base::Json toJson() const;
    static std::optional<SettingRows> fromJson(const base::Json &o);
};

} // namespace updraft::settings
