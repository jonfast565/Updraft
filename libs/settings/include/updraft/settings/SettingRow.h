// +--------------------------------------------------------------------------------------------------+
// | File:        SettingRow.h                                                                        |
// | Description: One setting as a window shows it.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/SystemReport.h"
#include "updraft/settings/Export.h"

#include <string>

namespace updraft::settings
{

// One setting as a window shows it. No value here is a secret (LocalSettings::shown).
struct UPDRAFT_SETTINGS_EXPORT SettingRow
{
    enum class Source
    {
        Default,
        Here,
        Fleet,
        Kept
    }; // Kept: the fleet may not change it
    std::string path;
    Source source = Source::Default;
    base::Json value; // in force; null = nothing is set, and there is nothing to say about it
    // what the machine's own file has, and what the fleet would have; null = nothing
    base::Json own;
    base::Json fleet;
    std::string lock;            // the lock that keeps it: the setting itself, a group of them, or "*"
    SystemReport::States system; // for what the operating system is to have: how it stands
};

} // namespace updraft::settings
