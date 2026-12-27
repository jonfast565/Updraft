// +--------------------------------------------------------------------------------------------------+
// | File:        SettingPart.h                                                                       |
// | Description: One field of a setting that has parts of its own.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/settings/Export.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace updraft::settings
{

// One field of a setting that has parts of its own. What a person reads and types is text; `write` puts it into the
// part of the JSON it stands for, and says what is wrong with it.
struct UPDRAFT_SETTINGS_EXPORT SettingPart
{
    enum Kind
    {
        Text,
        Number,
        Choice,
        Days,
        Lines,
        Secret,
        Block
    }; // Block: a text of several lines, kept as it is typed

    using Json = base::Json;
    using Check = std::function<std::string(const std::string&)>;
    // key: "serve.port", or "" when the entry is the value itself
    std::string key;
    std::string label;
    Kind kind = Text;
    std::string hint;
    std::vector<std::string> choices; // Choice: what is read; the first one is what it is without a value
    std::vector<Json> values;         // and what each stands for
    // Number
    std::int64_t least = 0;
    std::int64_t most = 0;
    Check check; // of what was typed, or of one line of it
    bool needed = false;
    bool file = false; // the path of a file of this computer
    // For a choice that changes more than one member (which kind of product), and for a part only some entries have.
    std::function<int(const Json&)> which;
    std::function<void(Json*, int)> pick;
    std::function<bool(const Json&)> has;

    std::string read(const Json& entry) const;          // a secret reads as "": see isSet
    bool isSet(const Json& entry) const;                // a secret that is there already
    std::string problem(const std::string& text) const; // "" also for what is not filled in yet
    void
    write(Json* entry,
          const std::string& text) const; // nothing for text that is wrong; empty text takes it out, but not a secret

private:
    // The trimmed pieces of the text that are not empty.
    static std::vector<std::string> filledIn(const std::string& text, char separator);
};

} // namespace updraft::settings
