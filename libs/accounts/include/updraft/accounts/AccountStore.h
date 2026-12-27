#pragma once
#include "updraft/accounts/Export.h"
#include "updraft/accounts/Role.h"
#include "updraft/db/Database.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft::accounts
{

struct Account
{
    std::string id; // random, never reused: what sessions and other tables refer to
    std::string name, displayName;
    Role role = Role::Viewer;
    bool rolePinned = false; // an admin set the role by hand; a company sign-in then leaves it alone
    bool enabled = true;
    std::string password;        // Argon2id text, "" = no password sign-in
    bool mustChange = false;     // the password was handed out by an admin
    std::string totpSecret;      // raw; "" = none
    bool totpConfirmed = false;  // a code from it was typed, so it counts
    std::string issuer, subject; // the identity at a company's provider, "" = none
    std::string operatorKey;     // the fingerprint of this person's signing key; for people to read, nothing trusts it
    std::int64_t created = 0, lastSignIn = 0; // Unix seconds, 0 = never

    bool secondFactor() const { return totpConfirmed && !totpSecret.empty(); }

    // Can sign in without a company's provider.
    bool localAdmin() const { return enabled && role == Role::Admin && !password.empty(); }
};

struct Session
{
    std::string id; // for lists and revoking; not the token
    std::string account;
    std::string method; // "password" or "sso"
    std::string address, client;
    std::string amr;     // how the provider says the person signed in ("pwd mfa"), "" when it did not
    std::string refresh; // the provider's refresh token sealed under the session's own token, "" = none
    std::int64_t created = 0, lastUsed = 0, expires = 0;
    std::int64_t renewBy = 0; // company sign-ins: past this the provider must confirm the person again; 0 = never
};

// The rows behind accounts and sessions, on the server's connection (or the local command's own). Everything is read from
// the database each time: the local command is another process, and what it disables must stop working at once.
// Tokens and recovery codes are stored as SHA-256 only; they are random, so no slower hash is needed.
class UPDRAFT_ACCOUNTS_EXPORT AccountStore
{
public:
    explicit AccountStore(db::Database& db)
        : m_db(db)
    {}

    // Adds its own tables ("auth_...") to a new or existing database and touches no other; refuses one from a newer build.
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

    // An on/off setting: `def` when it was never set, `onError` when the database cannot say, which must be the strict side.
    bool isOn(const std::string& name, bool def, bool onError) const;
    bool setSetting(const std::string& name, const std::string& value) const;

    static std::string hashOf(const std::string& secret); // SHA-256, hex
    static std::string newToken();                        // 32 random bytes, hex
    static std::string newId();

private:
    static Account read(const db::Row& r);
    static Session readSession(const db::Row& r);
    std::optional<Account> one(const std::string& where, const db::Params& p) const;
    db::Database& m_db;
};

} // namespace updraft::accounts
