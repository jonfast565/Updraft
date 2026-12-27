// +--------------------------------------------------------------------------------------------------+
// | File:        Record.h                                                                            |
// | Description: One OSV record, as far as it says which versions are affected.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/osv/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::osv
{

// One OSV record, as far as it says which versions are affected. A field of the wrong shape refuses the whole record.
struct UPDRAFT_OSV_EXPORT Record
{
    enum class EventKind
    {
        Introduced,
        Fixed,
        LastAffected,
        Limit
    };

    struct Event
    {
        EventKind kind;
        std::string version;
    };

    struct Range
    {
        std::string type;
        std::vector<Event> events;
    }; // SEMVER, ECOSYSTEM or GIT

    struct Affected
    {
        std::string ecosystem;
        std::string name;
        std::vector<Range> ranges;
        std::vector<std::string> versions;
    };

    std::string id;
    std::string modified;
    bool withdrawn = false;
    std::vector<Affected> affected;

    static bool validId(std::string_view id);
    static std::optional<Record> fromJson(const base::Json& o, std::string* why);
    // A file's record, or its array of records; nullopt when any of them is refused.
    static std::optional<std::vector<Record>> parse(std::string_view text, std::string* why);
};

} // namespace updraft::osv
