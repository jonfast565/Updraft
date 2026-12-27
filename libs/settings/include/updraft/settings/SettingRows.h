// +--------------------------------------------------------------------------------------------------+
// | File:        SettingRows.h                                                                       |
// | Description: All settings of one agent, for whoever sits at the computer.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/settings/Export.h"
#include "updraft/settings/SettingRow.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::settings
{

// All settings of one agent, for whoever sits at the computer.
struct UPDRAFT_SETTINGS_EXPORT SettingRows
{
    // What the agent does with a setting: from the configuration it works with, in the form the file has. Null = it has
    // none.
    using InForce = std::function<base::Json(const std::string& path)>;

    std::string version; // OwnSettings::version, for the edit
    std::vector<SettingRow> rows;

    static SettingRows of(const base::Json& own, const SettingsKeeper& fleet, const std::vector<std::string>& paths,
                          const InForce& inForce);
    const SettingRow* find(std::string_view path) const;
    static const char* sourceName(SettingRow::Source s); // "default", "here", "fleet", "kept"

    base::Json toJson() const;
    static std::optional<SettingRows> fromJson(const base::Json& o);

    static std::string lockOf(const std::string& path, const std::vector<std::string>& locks);

private:
    static base::Json rowJson(const SettingRow& row);
};

} // namespace updraft::settings
