// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsFile.h                                                                      |
// | Description: One signed piece of the settings of one machine (kind `settings`): everyday ones    |
// |              and the software put on it from the fleet server, protected ones from a person.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/model/SettingsSchema.h"
#include "updraft/model/Trust.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft
{

// One signed piece of the settings of one machine (kind `settings`): everyday ones and the software put on it from the
// fleet server, protected ones from a person. No two hold the same setting, so they can't contradict each other.
//
//   {"format": 1, "part": "everyday", "serial": 7, "machine": "<id>", "issued": "<time>", "settings": {"scripts":
//   {"enabled": true}}}
struct UPDRAFT_MODEL_EXPORT SettingsFile
{
    using Part = SettingsSchema::Part;
    static constexpr std::size_t kMaxBytes = 128 * 1024;

    Part part = Part::Everyday;
    std::int64_t serial = 0; // rises, for each machine and part
    std::string machine;
    base::TimePoint issued{};
    base::Json settings = base::Json::Object{};

    std::string dump() const;
    static std::optional<SettingsFile> parse(std::string_view json, std::string* why);
    static const char* rightFor(Part part);
    // Checks the signature first, then what it says: for this machine, by somebody who may set this part.
    static std::optional<SettingsFile> open(std::string_view json, std::string_view sigFile, const Trust& trust,
                                            std::string_view machine, base::TimePoint now, std::string* why);
};

} // namespace updraft
