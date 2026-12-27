// +--------------------------------------------------------------------------------------------------+
// | File:        AccessKeyStore.h                                                                    |
// | Description: The table of access keys.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/AccessKey.h"
#include "updraft/accounts/Export.h"
#include "updraft/db/Database.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft::accounts
{

// The table of access keys. Everything is read from the database each time, like the sessions.
class UPDRAFT_ACCOUNTS_EXPORT AccessKeyStore
{
public:
    explicit AccessKeyStore(db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;
    std::string add(AccessKey k, const std::string& secret) const; // its id, "" = refused
    std::optional<AccessKey> bySecret(const std::string& secret) const;
    std::vector<AccessKey> of(const std::string& account) const; // "" = everybody's; the newest first
    std::optional<AccessKey> byId(const std::string& id) const;
    void used(const std::string& id, std::int64_t now) const;
    bool remove(const std::string& id) const;
    bool removeAll(const std::string& account) const;

private:
    static AccessKey read(const db::Row& r);
    db::Database& m_db;
};

} // namespace updraft::accounts
