#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/MachineSettings.h"
#include "updraft/settings/Export.h"
#include "updraft/settings/SettingShape.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::settings
{

// What somebody at the computer wants to be different in its own file. Values are as LocalSettings::shown has them, so an edit that leaves
// a password alone doesn't know it.
//
//   {"format": 1, "base": "<version>", "changes": [{"do": "set", "path": "scripts.enabled", "value": true}, {"do": "keep", "path": "..."}]}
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

// The only thing that changes a machine's own file on behalf of a window. What it does not know in there stays as it is.
class UPDRAFT_SETTINGS_EXPORT OwnSettings
{
public:
    // Whether the program would start with that; `own`: the file alone, without the fleet's settings.
    using Parses = std::function<bool(const base::Json& config, std::string* why)>;

    // The file with the fleet's settings over it, as the program reads them; without one, all of them are.
    using Over = std::function<base::Json(const base::Json& own)>;

    struct Reader
    {
        Parses parses;
        SettingsFor whom = SettingsFor::Agents;
        Over over = {};
    };

    // Which file this is, by what everybody may see of it: nobody can try out passwords against it.
    static std::string version(const base::Json& own);
    // The new text of the file, or why not. `fleet`: what the fleet made for this machine.
    static std::optional<std::string> apply(std::string_view text, const SettingsKeeper& fleet,
                                            const SettingsEdit& edit, const Reader& reader, std::string* why);
    // The names of the settings that are different in the two files; with a word for the locks. Never a value.
    static std::vector<std::string> differences(const base::Json& before, const base::Json& after);
    // The locks without that one: a lock on a group, or on everything, becomes locks on its other settings.
    static std::vector<std::string> without(const std::vector<std::string>& locks, const std::string& path);

private:
    static std::string change(base::Json* own, const base::Json& fleet, const SettingsEdit& edit, SettingsFor whom);
    static std::string relock(base::Json* own, const SettingsEdit& edit);
};

} // namespace updraft::settings
