// +--------------------------------------------------------------------------------------------------+
// | File:        OwnSettings.h                                                                       |
// | Description: The only thing that changes a machine's own file on behalf of a window.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/settings/Export.h"
#include "updraft/settings/SettingsEdit.h"
#include "updraft/settings/SettingsFor.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::settings
{

// The only thing that changes a machine's own file on behalf of a window. What it does not know in there stays as it
// is.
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
    // The other settings that lock holds, too.
    static std::vector<std::string> othersUnder(const std::string& lock, const std::string& path);
    // What the file gets for a value that was set; false: `why` says what is wrong with it.
    static bool storedValue(const base::Json& own, const SettingsEdit::Change& wanted, SettingsFor whom,
                            base::Json* value, std::string* why);
};

} // namespace updraft::settings
