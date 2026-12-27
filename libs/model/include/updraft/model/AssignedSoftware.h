#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/model/Export.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace updraft
{

// The software a fleet puts on one machine: the settings `assigned` and `declined` of the part `software` (SettingsSchema). It names packages
// of the catalogue and nothing else: which version, where from and whether it may run at all is said by the policy and the grants.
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

// What a machine did about it. It tries a few times, with a pause between them, and then says so instead of trying for ever.
class UPDRAFT_MODEL_EXPORT AssignedRecord
{
public:
    using Item = AssignedSoftware::Item;
    static constexpr int kTries = 3;
    static constexpr std::chrono::minutes kApart{ 30 };

    static AssignedRecord parse(std::string_view text); // what dump() wrote; a damaged one is empty: it tries again
    std::string dump() const;                           // "" while there is nothing in it

    void keepOnly(const AssignedSoftware::Items& items);
    bool due(const std::string& package, const Item& item,
             base::TimePoint now) const; // it is not here, and is to be installed now
    void trying(const std::string& package, const Item& item, base::TimePoint now); // write it down before it starts
    void here(const std::string& package, const Item& item);                        // it is installed
    // Why one that is not here does not come: "failed" (often enough), "removed" (somebody here did, and may), "" = it is still tried.
    std::string why(const std::string& package, const Item& item) const;

private:
    struct Entry
    {
        std::int64_t number = 0;
        int tries = 0;
        bool done = false;
        base::TimePoint last{};
    };

    Entry of(const std::string& package, const Item& item) const;
    std::map<std::string, Entry> m_entries;
};

} // namespace updraft
