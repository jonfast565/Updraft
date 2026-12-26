#pragma once
#include "updraft/base/Json.h"
#include "updraft/settings/Export.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace updraft::settings {

// Whose settings: the old clients have fewer of them, with fewer fields and more kinds of addresses, and check paths as their system writes them.
enum class SettingsFor { Agents, OldClients };

// One field of a setting that has parts of its own. What a person reads and types is text; `write` puts it into the part of the JSON
// it stands for, and says what is wrong with it.
struct UPDRAFT_SETTINGS_EXPORT SettingPart {
    enum Kind { Text, Number, Choice, Days, Lines, Secret, Block };   // Block: a text of several lines, kept as it is typed
    using Json = base::Json;
    using Check = std::function<std::string(const std::string &)>;
    std::string key, label;                                     // key: "serve.port", or "" when the entry is the value itself
    Kind kind = Text;
    std::string hint;
    std::vector<std::string> choices;                           // Choice: what is read; the first one is what it is without a value
    std::vector<Json> values;                                   // and what each stands for
    std::int64_t least = 0, most = 0;                           // Number
    Check check;                                                // of what was typed, or of one line of it
    bool needed = false;
    bool file = false;                                          // the path of a file of this computer
    // For a choice that changes more than one member (which kind of product), and for a part only some entries have.
    std::function<int(const Json &)> which;
    std::function<void(Json *, int)> pick;
    std::function<bool(const Json &)> has;

    std::string read(const Json &entry) const;                  // a secret reads as "": see isSet
    bool isSet(const Json &entry) const;                        // a secret that is there already
    std::string problem(const std::string &text) const;         // "" also for what is not filled in yet
    void write(Json *entry, const std::string &text) const;     // nothing for text that is wrong; empty text takes it out, but not a secret
};

// How a setting of the type Object is filled in: one set of fields, a list of entries, or entries by name. The checks are the parsers'
// own where they may be used here; what only the agent reads is checked by the same rules (a test compares the two).
struct UPDRAFT_SETTINGS_EXPORT SettingShape {
    using Json = base::Json;
    enum Layout { One, List, Named };
    using For = SettingsFor;
    Layout layout = One;
    std::string entry;                                          // what one of them is called
    std::vector<SettingPart> parts;
    int most = 0;                                               // entries
    SettingPart::Check nameProblem;                             // Named
    std::function<std::string(const Json &)> problem;           // of the whole setting
    std::function<std::string(const Json &)> words;             // of one entry: "Mon, Tue, 22:00 to 05:00"
    Json fresh = Json::Object{};                                // a new entry

    static const SettingShape *of(const std::string &path, For whom = For::Agents);   // null: it has no parts
    static std::vector<std::string> paths();
    std::string summary(const Json &value) const;               // of the whole setting, in one line
};

} // namespace updraft::settings
