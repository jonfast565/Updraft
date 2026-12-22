#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

// The tags and the note operators keep about machines (fleet::MachineTags), with who changed them last and when.
class MachineAbout {
public:
    static constexpr std::size_t kMaxMachines = 1000;   // changed in one request

    using Json = updraft::base::Json;
    struct Entry {
        std::vector<std::string> tags;   // sorted
        std::string note, by, at;
        bool empty() const { return tags.empty() && note.empty(); }
    };
    // What to change about some machines: `tags` and `note` replace, `add` and `remove` work on what each has.
    struct Change {
        std::optional<std::vector<std::string>> tags;
        std::optional<std::string> note;
        std::vector<std::string> add, remove;
        static std::optional<Change> parse(const Json &body, std::string *why);
        Json summary() const;   // for the record: the tags, and only that the note changed
    };

    explicit MachineAbout(updraft::db::Database &db) : m_db(db) {}
    bool createTables() const;
    std::map<std::string, Entry> all() const;
    // All of them or none. The caller has checked that the machines are known.
    bool change(const std::vector<std::string> &machines, const Change &c, const std::string &by, updraft::base::TimePoint now, std::string *why) const;

private:
    static bool apply(const Change &c, Entry *e, std::string *why);
    bool save(const std::string &machine, const Entry &e) const;

    updraft::db::Database &m_db;
};
