#pragma once
#include "updraft/accounts/AccessKey.h"
#include "updraft/accounts/Export.h"
#include "updraft/db/Database.h"

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::accounts {

// What somebody let a program do in their name on the sign-in page of /mcp (OAuth). Like an access key, but the program holds a short-lived access
// token and a refresh token that is worth one use, and a company account can have one: its provider is asked at each renewal.
struct UPDRAFT_ACCOUNTS_EXPORT ClientGrant {
    static constexpr std::size_t kMaxEach = 20;                   // of one account; the one unused the longest makes room
    static constexpr std::int64_t kAccessLife = 15 * 60;          // seconds
    static constexpr std::int64_t kIdle = 30 * 24 * 3600;
    static constexpr std::int64_t kLongest = 90 * 24 * 3600;

    std::string id, account;
    std::string client;                  // who asked: its client id, the https address of its metadata document
    std::string name;                    // "Claude Code (claude.ai)": what it calls itself, and the host that says so
    std::string backTo;                  // the host the answer went to
    std::string method, amr;             // how the person signed in: "password" or "sso", as Session
    std::set<KeyScope> scopes;           // never KeyScope::Run
    std::int64_t created = 0, lastUsed = 0, expires = 0;
    std::string refresh;                 // the company provider's refresh token, sealed under the program's own; "" = none

    bool may(KeyScope s) const { return scopes.contains(s); }
    bool over(std::int64_t now) const { return now >= expires || now >= lastUsed + kIdle; }
    // What can be granted that way at all. Commands without a person need an access key that an admin made for it.
    static const std::set<KeyScope> &offered();
    static bool allowed(const std::set<KeyScope> &scopes);        // read, and nothing that is not offered
};

// The table of grants. Tokens are stored as hashes only. A refresh token names its family, which stays, and its turn, which changes with each use:
// a known family with another turn is a token that was used before, so somebody else has a copy, and the caller ends the grant.
class UPDRAFT_ACCOUNTS_EXPORT ClientGrantStore {
public:
    static constexpr const char *kAccess = "updraft_access_";          // for scanners of leaked secrets
    static constexpr const char *kRefresh = "updraft_refresh_";
    explicit ClientGrantStore(db::Database &db) : m_db(db) {}
    bool createTables() const;

    std::string add(ClientGrant g) const;                         // without tokens yet; its id, "" = refused
    static std::string newAccess();
    static std::string newFamily();                               // a first refresh token
    static std::string nextTurn(const std::string &refresh);      // the one after it, "" when it is none
    // New tokens for a grant that is still there: `refresh` ("" = none) takes the place of the one before. Access tokens go on until they end.
    bool issue(const ClientGrant &g, const std::string &access, std::int64_t accessUntil, const std::string &refresh) const;
    bool keepProviders(const std::string &id, const std::string &sealed) const;

    std::optional<ClientGrant> byAccess(const std::string &token, std::int64_t now) const;
    struct Shown { ClientGrant grant; bool current = false; };
    std::optional<Shown> byRefresh(const std::string &token) const;
    std::optional<ClientGrant> byId(const std::string &id) const;
    std::vector<ClientGrant> of(const std::string &account) const;                         // "" = everybody's; the newest first
    void used(const std::string &id, std::int64_t now) const;
    bool remove(const std::string &id) const;
    bool removeAll(const std::string &account) const;
    void dropOver(std::int64_t now) const;

private:
    static ClientGrant read(const db::Row &r);
    static bool split(const std::string &refresh, std::string *family, std::string *turn);
    db::Database &m_db;
};

} // namespace updraft::accounts
