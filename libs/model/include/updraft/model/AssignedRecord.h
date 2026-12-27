// +--------------------------------------------------------------------------------------------------+
// | File:        AssignedRecord.h                                                                    |
// | Description: What a machine did about it.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/model/AssignedSoftware.h"
#include "updraft/model/Export.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace updraft
{

// What a machine did about it. It tries a few times, with a pause between them, and then says so instead of trying for
// ever.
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
    // Why one that is not here does not come: "failed" (often enough), "removed" (somebody here did, and may), "" = it
    // is still tried.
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
