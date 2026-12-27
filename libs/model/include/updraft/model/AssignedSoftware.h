// +--------------------------------------------------------------------------------------------------+
// | File:        AssignedSoftware.h                                                                  |
// | Description: The software a fleet puts on one machine: the settings `assigned` and `declined` of |
// |              the part `software` (SettingsSchema).                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/model/Export.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>

namespace updraft
{

// The software a fleet puts on one machine: the settings `assigned` and `declined` of the part `software`
// (SettingsSchema). It names packages of the catalogue and nothing else: which version, where from and whether it may
// run at all is said by the policy and the grants.
class UPDRAFT_MODEL_EXPORT AssignedSoftware
{
public:
    static constexpr std::size_t kMax = 500;

    struct Item
    {
        std::int64_t number =
            0; // rises when the fleet asks once more, so what was done or given up before no longer counts
        bool required = false; // it stays: a person may not remove it, and it comes back. Else it is installed once
        bool operator==(const Item&) const = default;
    };

    using Items = std::map<std::string, Item>; // by package

    static std::optional<Items> parse(const base::Json& o,
                                      std::string* why); // {"fix": {"number": 7, "required": true}}; null = none
    static base::Json toJson(const Items& items);
};

} // namespace updraft
