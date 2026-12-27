// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsEdit.h                                                                      |
// | Description: What somebody at the computer wants to be different in its own file.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/settings/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::settings
{

// What somebody at the computer wants to be different in its own file. Values are as LocalSettings::shown has them, so
// an edit that leaves a password alone doesn't know it.
//
//   {"format": 1, "base": "<version>", "changes": [{"do": "set", "path": "scripts.enabled", "value": true}, {"do":
//   "keep", "path": "..."}]}
struct UPDRAFT_SETTINGS_EXPORT SettingsEdit
{
    enum class Do
    {
        Set,     // this value, in the machine's own file
        Clear,   // nothing in the machine's own file: what the agent does by itself
        Keep,    // the fleet may not change it any more (`locks`)
        GiveBack // it may again
    };

    struct Change
    {
        Do what;
        std::string path;
        base::Json value;
    };

    static constexpr std::size_t kMaxBytes = 256 * 1024;
    static constexpr std::size_t kMost = 500;

    std::string base; // OwnSettings::version of the file they were made on
    std::vector<Change> changes;

    std::string dump() const; // it may have a new password in it: never into a log or an argument
    static std::optional<SettingsEdit> parse(std::string_view text, std::string* why);
    std::vector<std::string> words() const; // for a record: "Terminal: Allowed set", never a value
};

} // namespace updraft::settings
