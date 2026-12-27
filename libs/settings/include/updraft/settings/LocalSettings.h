// +--------------------------------------------------------------------------------------------------+
// | File:        LocalSettings.h                                                                     |
// | Description: The settings that only the machine's own file has: whom it trusts and talks to, its |
// |              tokens, and the programs it uses.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/SettingsSchema.h"
#include "updraft/settings/Export.h"
#include "updraft/settings/SettingsFor.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::settings
{

// The settings that only the machine's own file has: whom it trusts and talks to, its tokens, and the programs it uses.
// They are no part of SettingsSchema, so no fleet can set them. What a person sees and changes of all settings, these
// and the fleet's, goes through here.
class UPDRAFT_SETTINGS_EXPORT LocalSettings
{
public:
    using Json = base::Json;
    using Schema = SettingsSchema::Entry;
    enum class Look
    {
        No,
        File,
        Folder
    }; // what the system's dialog chooses for it

    struct Entry
    {
        Schema schema;          // its `part` says nothing here
        bool secret = false;    // nobody gets to see it: only whether it is set
        const char* fixed = ""; // why it can't be changed here, "" = it can
    };

    static const std::vector<Entry>& entries();
    static const Entry* find(std::string_view path); // only these
    static const Schema* any(std::string_view path); // these and the fleet's
    static std::vector<const Schema*> all();         // the same, all of them
    static Look look(std::string_view path);

    // Keys of an agent.json that no window shows, each with its reason.
    struct Hidden
    {
        const char* path;
        const char* why;
    };

    static const std::vector<Hidden>& hidden();

    // What takes a secret's place wherever a value is shown. Given back, it means: as it was.
    static Json kept() { return Json().set("kept", true); }

    static bool isKept(const Json& v) { return v.isObject() && v.size() == 1 && v["kept"].asBool(); }

    // A value of the file as it is shown (and changed): no secrets in it, and a proxy in parts instead of an address.
    static Json shown(std::string_view path, const Json& stored);
    // The other way round; what is `kept` comes from `before`, the value the file has now. Null and why when it can't
    // be.
    static Json stored(std::string_view path, const Json& shown, const Json& before, std::string* why);
    static std::string problem(std::string_view path, const Json& shown,
                               SettingsFor whom = SettingsFor::Agents); // of the value alone, "" = good

private:
    static LocalSettings::Entry one(const char* path, SettingsSchema::Type type, std::int64_t least = 0,
                                    std::int64_t most = 0, std::vector<std::string> choices = {});
    static const char* secretIn(std::string_view path);
};

} // namespace updraft::settings
