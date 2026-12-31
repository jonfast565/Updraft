// +--------------------------------------------------------------------------------------------------+
// | File:        WakeStore.h                                                                         |
// | Description: How machines whose owners allow it can be woken: {"type":"machine_wake", machine,   |
// |              network, macs, send}.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"

#include <map>
#include <string>
#include <vector>

// How machines whose owners allow it can be woken: {"type":"machine_wake", machine, network, macs, send}. Hardware
// addresses are kept apart from the facts, so no rule, evidence or export shows them.
class WakeStore
{
public:
    using Json = updraft::base::Json;

    explicit WakeStore(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;
    // An empty network takes the machine out again. False when the entry is not valid.
    bool store(const Json& entry, const std::string& now) const;
    // For GET /admin/wake: each of `ids` with its network, addresses, presence, and an online machine there that may
    // send.
    // `machines`: the array of MachineStore::machines().
    Json plan(const std::vector<std::string>& ids, const Json& machines) const;

private:
    struct Entry
    {
        std::string network;
        std::vector<std::string> macs;
        bool sender = false;
    };

    std::map<std::string, Entry> all() const;
    // `senders`: by network, whoever may send there.
    static void addNetwork(const Entry& entry, const std::map<std::string, Json>& senders, Json* machine);

    updraft::db::Database& m_db;
};
