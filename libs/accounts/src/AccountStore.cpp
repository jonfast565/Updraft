#include "updraft/accounts/AccountStore.h"

#include "updraft/accounts/AccessKeyStore.h"
#include "updraft/accounts/Account.h"
#include "updraft/accounts/ClientGrantStore.h"
#include "updraft/accounts/Roles.h"
#include "updraft/accounts/Session.h"
#include "updraft/base/Base32.h"
#include "updraft/base/Crypto.h"
#include "updraft/db/Transaction.h"

#include <cstdlib>

namespace updraft::accounts
{

using base::Crypto;
using db::Params;
using db::Row;
using db::Value;

namespace
{

constexpr int kSchema = 1;
constexpr std::int64_t kDeviceLife = 90 * 24 * 3600;
const std::string kAccountCols =
    "id, name, display, role, role_pinned, enabled, password, must_change, totp_secret, totp_confirmed, ext_issuer, ext_subject, "
    "operator_key, created, last_sign_in";
const std::string kSessionCols =
    "id, account, method, address, client, amr, refresh, created, last_used, expires, renew_by";

Value orNull(const std::string& s)
{
    return s.empty() ? Value() : Value(s);
}

} // namespace

std::int64_t AccountStore::flag(bool b)
{
    return b ? 1 : 0;
}

std::string AccountStore::fromBase32(const std::string& text)
{
    return base::Base32::decode(text).value_or(std::string());
}

std::string AccountStore::hashOf(const std::string& secret)
{
    return Crypto::sha256Hex(secret);
}

std::string AccountStore::newToken()
{
    return Crypto::toHex(Crypto::randomBytes(32));
}

std::string AccountStore::newId()
{
    return Crypto::toHex(Crypto::randomBytes(8));
}

// Times are BIGINT: PostgreSQL's INTEGER has 32 bits.
bool AccountStore::createTables(std::string* err) const
{
    static const char* const kTables[] =
    {
        "CREATE TABLE IF NOT EXISTS auth_settings (name TEXT PRIMARY KEY, value TEXT NOT NULL)",
        R"(CREATE TABLE IF NOT EXISTS auth_accounts (
            id TEXT PRIMARY KEY, name TEXT NOT NULL UNIQUE, display TEXT NOT NULL, role TEXT NOT NULL, role_pinned INTEGER NOT NULL,
            enabled INTEGER NOT NULL, password TEXT NOT NULL, must_change INTEGER NOT NULL, totp_secret TEXT NOT NULL,
            totp_confirmed INTEGER NOT NULL, totp_step BIGINT NOT NULL, ext_issuer TEXT, ext_subject TEXT, operator_key TEXT NOT NULL,
            created BIGINT NOT NULL, last_sign_in BIGINT NOT NULL, UNIQUE (ext_issuer, ext_subject)))",
        R"(CREATE TABLE IF NOT EXISTS auth_sessions (
            id TEXT PRIMARY KEY, token_hash TEXT NOT NULL UNIQUE, account TEXT NOT NULL, method TEXT NOT NULL, address TEXT NOT NULL,
            client TEXT NOT NULL, amr TEXT NOT NULL, refresh TEXT NOT NULL, created BIGINT NOT NULL, last_used BIGINT NOT NULL,
            expires BIGINT NOT NULL, renew_by BIGINT NOT NULL))",
        "CREATE INDEX IF NOT EXISTS idx_auth_sessions_account ON auth_sessions(account)",
        "CREATE TABLE IF NOT EXISTS auth_recovery_codes (account TEXT NOT NULL, code_hash TEXT NOT NULL, PRIMARY KEY (account, code_hash))",
        "CREATE TABLE IF NOT EXISTS auth_devices (token_hash TEXT PRIMARY KEY, account TEXT NOT NULL, last_used BIGINT NOT NULL)",
        "INSERT INTO auth_settings(name, value) VALUES ('schema', '1') ON CONFLICT(name) DO NOTHING",
    };

    db::Transaction tx(m_db);
    bool ok = tx.started();

    for (const char* sql : kTables)
    {
        ok = ok && m_db.execute(sql);
    }

    ok = ok && AccessKeyStore(m_db).createTables() && ClientGrantStore(m_db).createTables();

    if (!ok)
    {
        if (err)
        {
            *err = m_db.lastError();
        }

        return false;
    }

    const auto schema = m_db.queryRow("SELECT value FROM auth_settings WHERE name = 'schema'");
    if (!schema || std::atoi(schema->text(0).c_str()) > kSchema)
    {
        if (err)
        {
            *err = "this database's accounts were made by a newer version of the fleet server";
        }

        return false;
    }

    return tx.commit();
}

Account AccountStore::read(const Row& r)
{
    Account account;
    account.id = r.text(0);
    account.name = r.text(1);
    account.displayName = r.text(2);
    const auto role = Roles::parse(r.text(3));
    account.role = role.value_or(Role::Viewer);
    account.rolePinned = r.integer(4) != 0;
    account.enabled = r.integer(5) != 0 && role; // a role this build does not know opens nothing
    account.password = r.text(6);
    account.mustChange = r.integer(7) != 0;
    account.totpSecret = fromBase32(r.text(8));
    account.totpConfirmed = r.integer(9) != 0;
    account.issuer = r.text(10);
    account.subject = r.text(11);
    account.operatorKey = r.text(12);
    account.created = r.integer(13);
    account.lastSignIn = r.integer(14);

    return account;
}

std::vector<Account> AccountStore::all() const
{
    std::vector<Account> out;

    if (const auto rows = m_db.query("SELECT " + kAccountCols + " FROM auth_accounts ORDER BY name"))
    {
        for (const Row& r : *rows)
        {
            out.push_back(read(r));
        }
    }

    return out;
}

std::optional<Account> AccountStore::one(const std::string& where, const Params& p) const
{
    const auto row = m_db.queryRow("SELECT " + kAccountCols + " FROM auth_accounts WHERE " + where, p);

    return row ? std::optional(read(*row)) : std::nullopt;
}

std::optional<Account> AccountStore::byId(const std::string& id) const
{
    return one("id = ?", { id });
}

std::optional<Account> AccountStore::byName(const std::string& name) const
{
    return one("name = ?", { name });
}

std::optional<Account> AccountStore::byIdentity(const std::string& issuer, const std::string& subject) const
{
    return one("ext_issuer = ? AND ext_subject = ?", { issuer, subject });
}

bool AccountStore::add(const Account& a) const
{
    return m_db.execute("INSERT INTO auth_accounts(" + kAccountCols +
                            ", totp_step) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,0) ON CONFLICT DO NOTHING",
                        {
                            a.id, a.name, a.displayName, std::string(Roles::name(a.role)), flag(a.rolePinned),
                            flag(a.enabled), a.password, flag(a.mustChange), base::Base32::encode(a.totpSecret),
                            flag(a.totpConfirmed), orNull(a.issuer), orNull(a.subject), a.operatorKey, a.created,
                            a.lastSignIn
                        }) &&
           m_db.changes() == 1;
}

bool AccountStore::save(const Account& a) const
{
    return m_db.execute(
               "UPDATE auth_accounts SET display = ?, role = ?, role_pinned = ?, enabled = ?, password = ?, must_change = ?, totp_secret = ?, "
               "totp_confirmed = ?, ext_issuer = ?, ext_subject = ?, operator_key = ? WHERE id = ?",
               {
                   a.displayName, std::string(Roles::name(a.role)), flag(a.rolePinned), flag(a.enabled), a.password,
                   flag(a.mustChange), base::Base32::encode(a.totpSecret), flag(a.totpConfirmed), orNull(a.issuer),
                   orNull(a.subject), a.operatorKey, a.id
               }) &&
           m_db.changes() == 1;
}

bool AccountStore::rehashed(const std::string& id, const std::string& from, const std::string& to) const
{
    return m_db.execute("UPDATE auth_accounts SET password = ? WHERE id = ? AND password = ?", { to, id, from });
}

void AccountStore::signedIn(const std::string& id, std::int64_t now) const
{
    m_db.execute("UPDATE auth_accounts SET last_sign_in = ? WHERE id = ?", { now, id });
}

// One statement decides, so two requests with the same code cannot both pass.
bool AccountStore::useStep(const std::string& id, std::int64_t step) const
{
    return m_db.execute("UPDATE auth_accounts SET totp_step = ? WHERE id = ? AND totp_step < ?", { step, id, step }) &&
           m_db.changes() == 1;
}

std::int64_t AccountStore::lastStep(const std::string& id) const
{
    const auto row = m_db.queryRow("SELECT totp_step FROM auth_accounts WHERE id = ?", { id });

    return row ? row->integer(0) : INT64_MAX;
}

bool AccountStore::setRecoveryCodes(const std::string& account, const std::vector<std::string>& codes) const
{
    bool ok = m_db.execute("DELETE FROM auth_recovery_codes WHERE account = ?", { account });

    for (const std::string& c : codes)
    {
        ok = ok && m_db.execute("INSERT INTO auth_recovery_codes(account, code_hash) VALUES (?,?)",
                                { account, hashOf(account + ":" + c) });
    }

    return ok;
}

bool AccountStore::useRecoveryCode(const std::string& account, const std::string& code) const
{
    return m_db.execute("DELETE FROM auth_recovery_codes WHERE account = ? AND code_hash = ?",
                        { account, hashOf(account + ":" + code) }) &&
           m_db.changes() == 1;
}

int AccountStore::recoveryCodesLeft(const std::string& account) const
{
    const auto row = m_db.queryRow("SELECT COUNT(*) FROM auth_recovery_codes WHERE account = ?", { account });

    return row ? int(row->integer(0)) : 0;
}

std::string AccountStore::addDevice(const std::string& account, std::int64_t now) const
{
    const std::string token = newToken();

    m_db.execute("DELETE FROM auth_devices WHERE last_used < ?", { now - kDeviceLife });

    // the ten used last stay
    m_db.execute("DELETE FROM auth_devices WHERE account = ? AND token_hash NOT IN "
                 "(SELECT token_hash FROM auth_devices WHERE account = ? ORDER BY last_used DESC, token_hash LIMIT 9)",
                 { account, account });
    m_db.execute("INSERT INTO auth_devices(token_hash, account, last_used) VALUES (?,?,?)",
                 { hashOf(token), account, now });
    return token;
}

std::string AccountStore::deviceOf(const std::string& account, const std::string& token, std::int64_t now) const
{
    if (token.size() != 64)
    {
        return {};
    }

    const std::string hash = hashOf(token);
    const auto row =
        m_db.queryRow("SELECT last_used FROM auth_devices WHERE token_hash = ? AND account = ?", { hash, account });

    return row && row->integer(0) >= now - kDeviceLife ? hash : std::string();
}

Session AccountStore::readSession(const Row& r)
{
    Session session;
    session.id = r.text(0);
    session.account = r.text(1);
    session.method = r.text(2);
    session.address = r.text(3);
    session.client = r.text(4);
    session.amr = r.text(5);
    session.refresh = r.text(6);
    session.created = r.integer(7);
    session.lastUsed = r.integer(8);
    session.expires = r.integer(9);
    session.renewBy = r.integer(10);

    return session;
}

std::string AccountStore::addSession(Session s, const std::string& token) const
{
    s.id = newId();

    const bool ok =
        m_db.execute("INSERT INTO auth_sessions(" + kSessionCols + ", token_hash) VALUES (?,?,?,?,?,?,?,?,?,?,?,?)",
                     {
                         s.id, s.account, s.method, s.address, s.client, s.amr, s.refresh, s.created, s.lastUsed,
                         s.expires, s.renewBy, hashOf(token)
                     });

    return ok ? s.id : std::string();
}

std::optional<Session> AccountStore::sessionByToken(const std::string& token) const
{
    if (token.size() != 64)
    {
        return std::nullopt;
    }

    const auto row =
        m_db.queryRow("SELECT " + kSessionCols + " FROM auth_sessions WHERE token_hash = ?", { hashOf(token) });

    return row ? std::optional(readSession(*row)) : std::nullopt;
}

std::vector<Session> AccountStore::sessions(const std::string& account) const
{
    std::vector<Session> out;

    if (const auto rows = m_db.query(
            "SELECT " + kSessionCols + " FROM auth_sessions WHERE account = ? ORDER BY created DESC, id", { account }))
    {
        for (const Row& r : *rows)
        {
            out.push_back(readSession(r));
        }
    }

    return out;
}

void AccountStore::touch(const std::string& id, std::int64_t now) const
{
    m_db.execute("UPDATE auth_sessions SET last_used = ? WHERE id = ?", { now, id });
}

bool AccountStore::renewed(const std::string& id, std::int64_t renewBy, const std::string& refresh,
                           const std::string& amr) const
{
    return m_db.execute("UPDATE auth_sessions SET renew_by = ?, refresh = ?, amr = ? WHERE id = ?",
                        { renewBy, refresh, amr, id }) &&
           m_db.changes() == 1;
}

bool AccountStore::endSession(const std::string& account, const std::string& id) const
{
    return m_db.execute("DELETE FROM auth_sessions WHERE account = ? AND id = ?", { account, id }) &&
           m_db.changes() == 1;
}

void AccountStore::endSessions(const std::string& account, const std::string& exceptId) const
{
    m_db.execute("DELETE FROM auth_sessions WHERE account = ? AND id <> ?", { account, exceptId });
}

void AccountStore::dropExpired(std::int64_t now, std::int64_t idleBefore) const
{
    m_db.execute("DELETE FROM auth_sessions WHERE expires <= ? OR last_used <= ?", { now, idleBefore });
}

bool AccountStore::isOn(const std::string& name, bool def, bool onError) const
{
    const auto rows = m_db.query("SELECT value FROM auth_settings WHERE name = ?", { name });

    if (!rows)
    {
        return onError;
    }

    return rows->empty() ? def : rows->front().text(0) == "on";
}

bool AccountStore::setSetting(const std::string& name, const std::string& value) const
{
    return m_db.execute(
        "INSERT INTO auth_settings(name, value) VALUES (?,?) ON CONFLICT(name) DO UPDATE SET value = excluded.value",
        { name, value });
}

} // namespace updraft::accounts
