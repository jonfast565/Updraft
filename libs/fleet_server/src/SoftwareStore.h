// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareStore.h                                                                     |
// | Description: What machines say about the software portal: {"type":"software", machine, catalog,  |
// |              manager, packages: [{id, kind, version, by}], missing?: {"<id>": {number, why}}},   |
// |              which packages of the catalogue were chosen there, and {"type":"software_request",  |
// |              machine, package, note?}, somebody there asking for one.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"

#include <map>
#include <set>
#include <string>

// What machines say about the software portal: {"type":"software", machine, catalog, manager, packages: [{id, kind,
// version, by}], missing?: {"<id>": {number, why}}}, which packages of the catalogue were chosen there, and
// {"type":"software_request", machine, package, note?}, somebody there asking for one.
class SoftwareStore
{
public:
    using Json = updraft::base::Json;
    static constexpr std::size_t kMaxPackages = 500;
    static constexpr std::size_t kMaxNote = 300;
    static constexpr std::int64_t kMaxAskedPerMachine = 50;

    explicit SoftwareStore(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;
    // False when the entry is not valid; it is not stored then.
    bool store(const Json& entry, const std::string& now) const;
    // One per machine and package: asking again brings the newer note and time.
    bool storeRequest(const Json& entry, const std::string& now) const;

    std::map<std::string, Json>
    all(const std::string& only = {}) const; // by machine: {catalog, manager, packages, received}; of one, or of each
    Json requests() const;                   // [{id, machine, package, note, at}], oldest first

private:
    static bool readPackage(const SoftwareStore::Json& p, std::set<std::string>* seen, SoftwareStore::Json* out);
    static bool readMissing(const SoftwareStore::Json& m, SoftwareStore::Json* out);
    static bool validNote(const std::string& note);

    updraft::db::Database& m_db;
};
