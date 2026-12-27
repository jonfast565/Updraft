// +--------------------------------------------------------------------------------------------------+
// | File:        MachineAbout.h                                                                      |
// | Description: The tags and the note operators keep about machines (fleet::MachineTags), with who  |
// |              changed them last and when.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"
#include "updraft/fleet/MachineCategories.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

// The tags and the note operators keep about machines (fleet::MachineTags), with who changed them last and when. Tags
// that are the value of a category are changed only as such (toValues), and a machine never gets two of one category,
// whoever asks.
class MachineAbout
{
public:
    static constexpr std::size_t kMaxMachines = 1000; // changed in one request

    using Json = updraft::base::Json;

    struct Entry
    {
        std::vector<std::string> tags; // sorted
        std::string note;
        std::string by;
        std::string at;

        bool empty() const { return tags.empty() && note.empty(); }
    };

    // What to change about some machines: `tags` and `note` replace, `add` and `remove` work on what each has.
    struct Change
    {
        std::optional<std::vector<std::string>> tags;
        std::optional<std::string> note;
        std::vector<std::string> add;
        std::vector<std::string> remove;
        bool values = false; // it sets values of categories, and nothing else
        static std::optional<Change> parse(const Json& body, std::string* why);
        // {"role": "kiosk", "site": null}
        static std::optional<Change> toValues(const Json& set, const updraft::fleet::MachineCategories& categories,
                                              std::string* why);
        Json summary() const; // for the record: the tags, and only that the note changed
    };

    explicit MachineAbout(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;
    std::map<std::string, Entry> all(const std::string& only = {}) const; // of one machine, or of each
    // All of them or none. The caller has checked that the machines are known.
    bool change(const std::vector<std::string>& machines, const Change& c,
                const updraft::fleet::MachineCategories& categories, const std::string& by,
                updraft::base::TimePoint now, std::string* why) const;
    // The tags that the change would give to one of them or take from it.
    std::set<std::string> touched(const std::vector<std::string>& machines, const Change& c) const;

private:
    static bool apply(const Change& c, const updraft::fleet::MachineCategories& categories, Entry* e, std::string* why);
    bool save(const std::string& machine, const Entry& e) const;

    updraft::db::Database& m_db;
};
