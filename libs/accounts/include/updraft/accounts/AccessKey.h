#pragma once
#include "updraft/accounts/EndpointTable.h"
#include "updraft/accounts/Export.h"
#include "updraft/accounts/Role.h"
#include "updraft/db/Database.h"

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::accounts {

// What a person lets a program do in their name, each on its own. Never more than the person's role allows at that moment.
enum class KeyScope {
    Read,      // what a viewer sees
    Private,   // also what is for operators: script texts, output, install logs, the server's record, hardware addresses
    Change,    // changes that need no signature
    Sign,      // changes the server signs: versions, settings, assigned software
    Run        // commands that automation signs, with nobody looking first
};

class UPDRAFT_ACCOUNTS_EXPORT KeyScopes {
public:
    static const std::vector<KeyScope> &all();
    static const char *name(KeyScope s);                          // "read", "private", "change", "approve", "run"
    static std::optional<KeyScope> parse(std::string_view name);
    static Role least(KeyScope s);                                // the role somebody needs to hand it on
    // What a call of this endpoint takes; nullopt: it is for people only.
    static std::optional<KeyScope> of(const Endpoint &e);
};

// A person's access key for a program (the MCP endpoint): its secret is shown once and stored as a hash.
struct UPDRAFT_ACCOUNTS_EXPORT AccessKey {
    static constexpr std::size_t kMaxEach = 20;                   // of one account
    static constexpr std::int64_t kLongest = 366 * 24 * 3600;     // seconds
    static constexpr const char *kPrefix = "updraft_key_";        // so that a scanner for leaked secrets finds one

    std::string id, account, name;
    std::set<KeyScope> scopes;
    std::int64_t created = 0, lastUsed = 0, expires = 0;          // Unix seconds, lastUsed 0 = never

    bool may(KeyScope s) const { return scopes.contains(s); }
    static std::string newSecret();
    static bool isSecret(std::string_view text);                  // whether it looks like one, before it goes into a command somebody pastes
    static std::string scopesText(const std::set<KeyScope> &scopes);                       // "read private"
    static std::optional<std::set<KeyScope>> scopesFrom(std::string_view text);            // nullopt: one is unknown, or "read" is missing
};

// The table of access keys. Everything is read from the database each time, like the sessions.
class UPDRAFT_ACCOUNTS_EXPORT AccessKeyStore {
public:
    explicit AccessKeyStore(db::Database &db) : m_db(db) {}
    bool createTables() const;
    std::string add(AccessKey k, const std::string &secret) const;                         // its id, "" = refused
    std::optional<AccessKey> bySecret(const std::string &secret) const;
    std::vector<AccessKey> of(const std::string &account) const;                           // "" = everybody's; the newest first
    std::optional<AccessKey> byId(const std::string &id) const;
    void used(const std::string &id, std::int64_t now) const;
    bool remove(const std::string &id) const;
    bool removeAll(const std::string &account) const;

private:
    static AccessKey read(const db::Row &r);
    db::Database &m_db;
};

} // namespace updraft::accounts
