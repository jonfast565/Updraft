// +--------------------------------------------------------------------------------------------------+
// | File:        SystemRecord.h                                                                      |
// | Description: What a machine did about each of them, and what was there before.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"
#include "updraft/model/SystemItem.h"
#include "updraft/model/SystemState.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// What a machine did about each of them, and what was there before. The value from before is on the disk before
// anything is changed, so a crash in between loses nothing.
class UPDRAFT_MODEL_EXPORT SystemRecord
{
public:
    static constexpr int kFights = 3; // so often a day somebody else may change one before the agent stops fighting
    static constexpr std::int64_t kDay = 24 * 60 * 60;

    struct Entry
    {
        base::Json wanted; // SystemItem::wanted() of what was set
        base::Json before; // what was there, as the one who reads and writes it says; null = nothing was there
        base::Json ours;   // what was there once it was set: only that is ever taken back
        bool set = false;  // it was read back as wanted
        base::Json trial;  // while the settings are on trial: what to go back to when they fail; null = nothing
        SystemState state;
        std::vector<std::int64_t> changedBack; // when, in seconds since 1970; the last day only
        std::int64_t tried = 0;
    };

    static SystemRecord
    parse(std::string_view text);               // what dump() wrote; a damaged one is empty: then nothing is taken back
    static bool damaged(std::string_view text); // it is more than that, or something else
    std::string dump() const;                   // "" while there is nothing in it

    Entry* find(const std::string& id);
    const Entry* find(const std::string& id) const;
    // Before it is changed. What was there first stays written down, however often the wish changes afterwards.
    Entry& begin(const SystemItem& item, const base::Json& before, std::int64_t now);

    void forget(const std::string& id) { m_entries.erase(id); }

    void rename(const std::string& from, const std::string& to); // the same thing under another name

    const std::map<std::string, Entry>& all() const { return m_entries; }

    // Somebody else changed it: writes that down. False when it happened too often, so that it rests until a day after
    // the last try.
    bool mayPutBack(const std::string& id, std::int64_t now);

private:
    std::map<std::string, Entry> m_entries;
};

} // namespace updraft
