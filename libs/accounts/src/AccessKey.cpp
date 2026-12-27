#include "updraft/accounts/AccessKey.h"

#include "updraft/accounts/AccountStore.h"
#include "updraft/base/Text.h"

namespace updraft::accounts
{

namespace
{

const std::string kCols = "id, account, name, scopes, created, last_used, expires";

}

const std::vector<KeyScope>& KeyScopes::all()
{
    static const std::vector<KeyScope> s =
    {
        KeyScope::Read, KeyScope::Private, KeyScope::Change, KeyScope::Sign, KeyScope::Run
    };

    return s;
}

const char* KeyScopes::name(KeyScope s)
{
    static const char* const names[] = { "read", "private", "change", "approve", "run" };
    return names[int(s)];
}

std::optional<KeyScope> KeyScopes::parse(std::string_view text)
{
    for (const KeyScope s : all())
    {
        if (text == name(s))
        {
            return s;
        }
    }

    return std::nullopt;
}

Role KeyScopes::least(KeyScope s)
{
    return s == KeyScope::Read ? Role::Viewer : s >= KeyScope::Sign ? Role::Admin : Role::Operator;
}

std::optional<KeyScope> KeyScopes::of(const Endpoint& e)
{
    if (e.access < Access::Viewer)
    {
        return std::nullopt; // signing in, and a person's own account
    }

    if (e.access == Access::Approving)
    {
        return KeyScope::Sign;
    }

    if (e.access == Access::Automatic)
    {
        return KeyScope::Run;
    }

    const bool asks = e.method == "GET" || e.pattern == "/admin/assignments/preview";
    if (!asks)
    {
        return KeyScope::Change;
    }

    return e.access == Access::Viewer ? KeyScope::Read : KeyScope::Private;
}

std::string AccessKey::newSecret()
{
    return kPrefix + AccountStore::newToken();
}

bool AccessKey::isSecret(std::string_view text)
{
    static const std::string prefix = kPrefix;
    return text.size() == prefix.size() + 64 && text.starts_with(prefix) &&
           text.find_first_not_of("0123456789abcdef", prefix.size()) == std::string_view::npos;
}

std::string AccessKey::scopesText(const std::set<KeyScope>& scopes)
{
    std::string out;

    for (const KeyScope s : scopes)
    {
        out += (out.empty() ? "" : " ") + std::string(KeyScopes::name(s));
    }

    return out;
}

std::optional<std::set<KeyScope>> AccessKey::scopesFrom(std::string_view text)
{
    std::set<KeyScope> out;

    for (const std::string& word : base::Text::split(std::string(text), ' '))
    {
        const auto s = KeyScopes::parse(word);

        if (!s)
        {
            return std::nullopt;
        }

        out.insert(*s);
    }

    return out.contains(KeyScope::Read) ? std::optional(out) : std::nullopt;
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
    AccessKey k
    {
        r.text(0),
        r.text(1),
        r.text(2),
        {},
        r.integer(4),
        r.integer(5),
        r.integer(6)
    };

    k.scopes =
        AccessKey::scopesFrom(r.text(3)).value_or(std::set<KeyScope>()); // one this build does not know opens nothing
    return k;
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

    const auto r = m_db.queryRow("SELECT " + kCols + " FROM auth_access_keys WHERE secret_hash = ?",
                                 { AccountStore::hashOf(secret) });
    return r ? std::optional(read(*r)) : std::nullopt;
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
    const auto r = m_db.queryRow("SELECT " + kCols + " FROM auth_access_keys WHERE id = ?", { id });
    return r ? std::optional(read(*r)) : std::nullopt;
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
