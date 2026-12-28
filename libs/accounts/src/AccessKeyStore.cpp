#include "updraft/accounts/AccessKeyStore.h"

#include "updraft/accounts/AccessKey.h"
#include "updraft/accounts/AccountStore.h"
#include "updraft/accounts/KeyScope.h"

namespace updraft::accounts
{

namespace
{

const std::string kCols = "id, account, name, scopes, created, last_used, expires";

}

bool AccessKeyStore::createTables() const
{
    return m_db.execute(R"(CREATE TABLE IF NOT EXISTS auth_access_keys (
                               id TEXT PRIMARY KEY, secret_hash TEXT NOT NULL UNIQUE, account TEXT NOT NULL, name TEXT NOT NULL, scopes TEXT NOT NULL,
                               created BIGINT NOT NULL, last_used BIGINT NOT NULL, expires BIGINT NOT NULL))") &&
           m_db.execute("CREATE INDEX IF NOT EXISTS idx_auth_access_keys_account ON auth_access_keys(account)");
}

AccessKey AccessKeyStore::read(const db::Row& r)
{
    AccessKey key
    {
        r.text(0),
        r.text(1),
        r.text(2),
        {},
        r.integer(4),
        r.integer(5),
        r.integer(6)
    };

    key.scopes =
        AccessKey::scopesFrom(r.text(3)).value_or(std::set<KeyScope>()); // one this build does not know opens nothing
    return key;
}

std::string AccessKeyStore::add(AccessKey k, const std::string& secret) const
{
    k.id = AccountStore::newId();

    const bool ok = m_db.execute("INSERT INTO auth_access_keys(" + kCols + ", secret_hash) VALUES (?,?,?,?,?,?,?,?)",
                                 {
                                     k.id, k.account, k.name, AccessKey::scopesText(k.scopes), k.created, k.lastUsed,
                                     k.expires, AccountStore::hashOf(secret)
                                 });

    return ok ? k.id : std::string();
}

std::optional<AccessKey> AccessKeyStore::bySecret(const std::string& secret) const
{
    static const std::string prefix = AccessKey::kPrefix;
    if (secret.size() != prefix.size() + 64 || !secret.starts_with(prefix))
    {
        return std::nullopt;
    }

    const auto row = m_db.queryRow("SELECT " + kCols + " FROM auth_access_keys WHERE secret_hash = ?",
                                   { AccountStore::hashOf(secret) });

    return row ? std::optional(read(*row)) : std::nullopt;
}

std::vector<AccessKey> AccessKeyStore::of(const std::string& account) const
{
    std::vector<AccessKey> out;

    if (const auto rows = m_db.query("SELECT " + kCols +
                                         " FROM auth_access_keys WHERE ? = '' OR account = ? ORDER BY created DESC, id",
                                     { account, account }))
    {
        for (const db::Row& r : *rows)
        {
            out.push_back(read(r));
        }
    }

    return out;
}

std::optional<AccessKey> AccessKeyStore::byId(const std::string& id) const
{
    const auto row = m_db.queryRow("SELECT " + kCols + " FROM auth_access_keys WHERE id = ?", { id });

    return row ? std::optional(read(*row)) : std::nullopt;
}

void AccessKeyStore::used(const std::string& id, std::int64_t now) const
{
    m_db.execute("UPDATE auth_access_keys SET last_used = ? WHERE id = ?", { now, id });
}

bool AccessKeyStore::remove(const std::string& id) const
{
    return m_db.execute("DELETE FROM auth_access_keys WHERE id = ?", { id });
}

bool AccessKeyStore::removeAll(const std::string& account) const
{
    return m_db.execute("DELETE FROM auth_access_keys WHERE account = ?", { account });
}

} // namespace updraft::accounts
