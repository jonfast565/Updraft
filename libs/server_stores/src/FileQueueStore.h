// +--------------------------------------------------------------------------------------------------+
// | File:        FileQueueStore.h                                                                    |
// | Description: How far machines are with their file operations, as each said last (report          |
// |              "files"): how many there are, how far in all, and how it stands with those that     |
// |              commands asked for.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"

#include <map>
#include <string>

// How far machines are with their file operations, as each said last (report "files"): how many there are, how far in
// all, and how it stands with those that commands asked for. Which files they are is in a letter that nobody here can
// read.
class FileQueueStore
{
public:
    using Json = updraft::base::Json;

    explicit FileQueueStore(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;
    bool store(const Json& entry, const std::string& now) const;

    Json queue(const std::string& machine) const; // {received, open, thousandths, sealed}; empty: it said nothing
    Json queues(const std::string& since)
        const; // [{machine, received, open, thousandths}]: open ones, and those heard of since
    std::map<std::string, Json> progress(const std::string& command) const; // machine -> {state, thousandths, number}

private:
    static constexpr std::size_t kMaxLetter = 256 * 1024; // in base64
    static constexpr std::size_t kMaxJobs = 1000;

    bool storeJob(const std::string& machine, const Json& job) const;

    updraft::db::Database& m_db;
};
