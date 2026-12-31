// +--------------------------------------------------------------------------------------------------+
// | File:        MachineChanges.h                                                                    |
// | Description: What changed on a machine from one report to the next: before, after, and when the  |
// |              server heard of it (fleet::ChangeWords names each item).                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

// What changed on a machine from one report to the next: before, after, and when the server heard of it
// (fleet::ChangeWords names each item).
//
// Kept per machine and source is what was last known. A value that is missing or unknown is not a change and leaves
// that as it is; only a list that is sent whole says by leaving something out that it is gone. The first report of a
// source is where its history begins. When the machine's owner switches a source off, what was known from it goes, with
// its history.
class MachineChanges
{
public:
    using Json = updraft::base::Json;
    static constexpr std::int64_t kMostPerMachine = 2000; // the oldest go first: no machine can fill the database
    static constexpr int kPage = 200;
    static constexpr int kMaxPage = 1000;

    explicit MachineChanges(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;
    void note(const Json& entry, const std::string& now) const; // a report that was stored
    // Newest first, below `before` when it is given: [{id, machine, at, item, before, after}]. `more`: whether there
    // are older ones.
    Json list(const std::string& machine, std::int64_t before, int limit, bool* more) const;
    // Up to `most` of the oldest that are older than `cutoff`; how many went, -1 when the database refused.
    std::int64_t removeOld(const std::string& cutoff, std::int64_t most) const;

private:
    using Items = std::map<std::string, std::string>; // "" = it is not there

    struct Known
    {
        Items items;
        std::set<std::string> whole; // lists that were sent whole: "product", "disk"
        bool operator==(const Known&) const = default;
    };

    struct Heard
    {
        std::string source;
        Known now;
        bool off = false;
    };

    struct Change
    {
        std::string item;
        std::string before;
        std::string after;
    };

    void terms(const Json& entry, const std::string& now) const;
    std::vector<Heard> read(const Json& entry) const;
    void state(const Json& entry, std::vector<Heard>* out) const;
    void telemetry(const Json& entry, std::vector<Heard>* out) const;
    static void disks(const Json& entry, std::vector<Heard>* out);
    static void system(const Json& entry, std::vector<Heard>* out);
    void events(const Json& entry, const std::string& now) const;
    static void accounts(const Json& entry, std::vector<Heard>* out);
    void software(const Json& entry, std::vector<Heard>* out) const;
    static std::vector<Change> between(Known* known, const Known& now);
    static void compare(Known* known, const std::string& item, const std::string& value,
                        std::vector<Change>* out); // one item of between()
    static bool same(const std::string& item, const std::string& a, const std::string& b);
    static std::string listOf(const std::string& item);
    static void put(Known* k, const std::string& item, const std::string& value);

    bool knows(const std::string& machine, const std::string& source,
               const std::string& item) const; // an item, or "package." for any of a list
    Known known(const std::string& machine, const std::string& source, bool* any) const;
    void keep(const std::string& machine, const std::string& source, const Known& k) const;
    void forget(const std::string& machine, const std::string& source, bool history) const;
    void add(const std::string& machine, const std::string& source, const std::vector<Change>& changes,
             const std::string& now) const;

    updraft::db::Database& m_db;
};
