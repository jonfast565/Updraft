// +--------------------------------------------------------------------------------------------------+
// | File:        ClientGrantStore.h                                                                  |
// | Description: The table of grants.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/ClientGrant.h"
#include "updraft/accounts/Export.h"
#include "updraft/db/Database.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft::accounts
{

// The table of grants. Tokens are stored as hashes only. A refresh token names its family, which stays, and its turn,
// which changes with each use: a known family with another turn is a token that was used before, so somebody else has a
// copy, and the caller ends the grant.
class UPDRAFT_ACCOUNTS_EXPORT ClientGrantStore
{
public:
    static constexpr const char* kAccess = "updraft_access_"; // for scanners of leaked secrets
    static constexpr const char* kRefresh = "updraft_refresh_";

    explicit ClientGrantStore(db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;

    std::string add(ClientGrant g) const; // without tokens yet; its id, "" = refused
    static std::string newAccess();
    static std::string newFamily();                          // a first refresh token
    static std::string nextTurn(const std::string& refresh); // the one after it, "" when it is none
    // New tokens for a grant that is still there: `refresh` ("" = none) takes the place of the one before. Access
    // tokens go on until they end.
    bool issue(const ClientGrant& g, const std::string& access, std::int64_t accessUntil,
               const std::string& refresh) const;
    bool keepProviders(const std::string& id, const std::string& sealed) const;

    std::optional<ClientGrant> byAccess(const std::string& token, std::int64_t now) const;

    struct Shown
    {
        ClientGrant grant;
        bool current = false;
    };

    std::optional<Shown> byRefresh(const std::string& token) const;
    std::optional<ClientGrant> byId(const std::string& id) const;
    std::vector<ClientGrant> of(const std::string& account) const; // "" = everybody's; the newest first
    void used(const std::string& id, std::int64_t now) const;
    bool remove(const std::string& id) const;
    bool removeAll(const std::string& account) const;
    void dropOver(std::int64_t now) const;

private:
    static ClientGrant read(const db::Row& r);
    static bool split(const std::string& refresh, std::string* family, std::string* turn);
    db::Database& m_db;
};

} // namespace updraft::accounts
