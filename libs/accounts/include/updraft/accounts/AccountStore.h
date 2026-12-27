// +--------------------------------------------------------------------------------------------------+
// | File:        AccountStore.h                                                                      |
// | Description: The rows behind accounts and sessions, on the server's connection (or the local     |
// |              command's own).                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Account.h"
#include "updraft/accounts/Export.h"
#include "updraft/accounts/Session.h"
#include "updraft/db/Database.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft::accounts
{

// The rows behind accounts and sessions, on the server's connection (or the local command's own). Everything is read
// from the database each time: the local command is another process, and what it disables must stop working at once.
// Tokens and recovery codes are stored as SHA-256 only; they are random, so no slower hash is needed.
class UPDRAFT_ACCOUNTS_EXPORT AccountStore
{
public:
    explicit AccountStore(db::Database& db)
        : m_db(db)
    {}

    // Adds its own tables ("auth_...") to a new or existing database and touches no other; refuses one from a newer
    // build.
    bool createTables(std::string* err) const;

    db::Database& db() const { return m_db; }

    std::vector<Account> all() const;
    std::optional<Account> byId(const std::string& id) const;
    std::optional<Account> byName(const std::string& name) const;
    std::optional<Account> byIdentity(const std::string& issuer, const std::string& subject) const;
    bool add(const Account& a) const;  // false: the name or the identity is taken
    bool save(const Account& a) const; // every field but id, name, created, and those with their own call below
    bool rehashed(const std::string& id, const std::string& from, const std::string& to) const;
    void signedIn(const std::string& id, std::int64_t now) const;
    bool useStep(const std::string& id,
                 std::int64_t step) const; // an authenticator step, once; false when already used
    std::int64_t lastStep(const std::string& id) const;

    bool setRecoveryCodes(const std::string& account, const std::vector<std::string>& codes) const;
    bool useRecoveryCode(const std::string& account, const std::string& code) const; // true once per code
    int recoveryCodesLeft(const std::string& account) const;

    // A device that signed in before: its token is no credential, it only has its own allowance of tries.
    std::string addDevice(const std::string& account, std::int64_t now) const; // the new token
    std::string deviceOf(const std::string& account, const std::string& token,
                         std::int64_t now) const; // its hash, "" when unknown

    std::string addSession(Session s, const std::string& token) const; // the session's id
    std::optional<Session> sessionByToken(const std::string& token) const;
    std::vector<Session> sessions(const std::string& account) const; // newest first
    void touch(const std::string& id, std::int64_t now) const;
    bool renewed(const std::string& id, std::int64_t renewBy, const std::string& refresh, const std::string& amr) const;
    bool endSession(const std::string& account, const std::string& id) const;
    void endSessions(const std::string& account, const std::string& exceptId = {}) const;
    void dropExpired(std::int64_t now, std::int64_t idleBefore) const;

    // An on/off setting: `def` when it was never set, `onError` when the database cannot say, which must be the strict
    // side.
    bool isOn(const std::string& name, bool def, bool onError) const;
    bool setSetting(const std::string& name, const std::string& value) const;

    static std::string hashOf(const std::string& secret); // SHA-256, hex
    static std::string newToken();                        // 32 random bytes, hex
    static std::string newId();

private:
    static std::int64_t flag(bool b);
    static std::string fromBase32(const std::string& text);

    static Account read(const db::Row& r);
    static Session readSession(const db::Row& r);
    std::optional<Account> one(const std::string& where, const db::Params& p) const;
    db::Database& m_db;
};

} // namespace updraft::accounts
