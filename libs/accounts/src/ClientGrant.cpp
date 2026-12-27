#include "updraft/accounts/ClientGrant.h"

#include "updraft/accounts/AccountStore.h"
#include "updraft/base/Secret.h"

#include <algorithm>

namespace updraft::accounts
{

namespace
{

constexpr std::size_t kToken = 64; // AccountStore::newToken()
const std::string kCols =
    "g.id, g.account, g.client, g.name, g.back_to, g.method, g.amr, g.scopes, g.created, g.last_used, g.expires, g.refresh";

}

const std::set<KeyScope>& ClientGrant::offered()
{
    static const std::set<KeyScope> s = { KeyScope::Read, KeyScope::Private, KeyScope::Change, KeyScope::Sign };
    return s;
}

bool ClientGrant::allowed(const std::set<KeyScope>& scopes)
{
    return scopes.contains(KeyScope::Read) && std::all_of(scopes.begin(), scopes.end(),
                                                          [](KeyScope s)
                                                          {
                                                              return offered().contains(s);
                                                          });
}

bool ClientGrantStore::createTables() const
{
    return m_db.execute(R"(CREATE TABLE IF NOT EXISTS auth_grants (
                               id TEXT PRIMARY KEY, account TEXT NOT NULL, client TEXT NOT NULL, name TEXT NOT NULL, back_to TEXT NOT NULL, method TEXT NOT NULL,
                               amr TEXT NOT NULL, scopes TEXT NOT NULL, created BIGINT NOT NULL, last_used BIGINT NOT NULL, expires BIGINT NOT NULL,
                               refresh TEXT NOT NULL, family_hash TEXT NOT NULL, turn_hash TEXT NOT NULL))") &&
           m_db.execute("CREATE INDEX IF NOT EXISTS idx_auth_grants_account ON auth_grants(account)") &&
           m_db.execute("CREATE INDEX IF NOT EXISTS idx_auth_grants_family ON auth_grants(family_hash)") &&
           m_db.execute(
               "CREATE TABLE IF NOT EXISTS auth_grant_tokens (token_hash TEXT PRIMARY KEY, grant_id TEXT NOT NULL, expires BIGINT NOT NULL)") &&
           m_db.execute("CREATE INDEX IF NOT EXISTS idx_auth_grant_tokens_grant ON auth_grant_tokens(grant_id)");
}

ClientGrant ClientGrantStore::read(const db::Row& r)
{
    ClientGrant g
    {
        r.text(0),
        r.text(1),
        r.text(2),
        r.text(3),
        r.text(4),
        r.text(5),
        r.text(6),
        {},
        r.integer(8),
        r.integer(9),
        r.integer(10),
        r.text(11)
    };

    const auto scopes = AccessKey::scopesFrom(r.text(7));
    if (scopes && ClientGrant::allowed(*scopes))
    {
        g.scopes = *scopes; // a row that says more than it can opens nothing
    }

    return g;
}

std::string ClientGrantStore::add(ClientGrant g) const
{
    if (!ClientGrant::allowed(g.scopes))
    {
        return {};
    }

    g.id = AccountStore::newId();
    const bool ok = m_db.execute(
        "INSERT INTO auth_grants(id, account, client, name, back_to, method, amr, scopes, created, last_used, expires, refresh, family_hash, turn_hash) "
        "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,'','')",
        {
            g.id, g.account, g.client, g.name, g.backTo, g.method, g.amr, AccessKey::scopesText(g.scopes), g.created,
            g.lastUsed, g.expires, g.refresh
        });
    return ok ? g.id : std::string();
}

std::string ClientGrantStore::newAccess()
{
    return kAccess + AccountStore::newToken();
}

std::string ClientGrantStore::newFamily()
{
    return kRefresh + AccountStore::newToken() + AccountStore::newToken();
}

std::string ClientGrantStore::nextTurn(const std::string& refresh)
{
    std::string family, turn;
    return split(refresh, &family, &turn) ? kRefresh + family + AccountStore::newToken() : std::string();
}

bool ClientGrantStore::split(const std::string& refresh, std::string* family, std::string* turn)
{
    static const std::string prefix = kRefresh;

    if (refresh.size() != prefix.size() + 2 * kToken || !refresh.starts_with(prefix))
    {
        return false;
    }

    *family = refresh.substr(prefix.size(), kToken);
    *turn = refresh.substr(prefix.size() + kToken);
    return true;
}

bool ClientGrantStore::issue(const ClientGrant& g, const std::string& access, std::int64_t accessUntil,
                             const std::string& refresh) const
{
    std::string family, turn;

    if (!refresh.empty() && !split(refresh, &family, &turn))
    {
        return false;
    }

    const auto hashed = [](const std::string& s)
    {
        return s.empty() ? s : AccountStore::hashOf(s);
    };

    db::Transaction tx(m_db);
    const bool ok =
        tx.started() &&
        m_db.execute(
            "UPDATE auth_grants SET family_hash = ?, turn_hash = ?, refresh = ?, expires = ?, last_used = ? WHERE id = ?",
            { hashed(family), hashed(turn), g.refresh, g.expires, g.lastUsed, g.id }) &&
        m_db.changes() == 1 // the local command may have ended it meanwhile
        && m_db.execute("INSERT INTO auth_grant_tokens(token_hash, grant_id, expires) VALUES (?,?,?)",
                        { AccountStore::hashOf(access), g.id, accessUntil });
    return ok && tx.commit();
}

bool ClientGrantStore::keepProviders(const std::string& id, const std::string& sealed) const
{
    return m_db.execute("UPDATE auth_grants SET refresh = ? WHERE id = ?", { sealed, id });
}

std::optional<ClientGrant> ClientGrantStore::byAccess(const std::string& token, std::int64_t now) const
{
    static const std::string prefix = kAccess;
    if (token.size() != prefix.size() + kToken || !token.starts_with(prefix))
    {
        return std::nullopt;
    }

    const auto r = m_db.queryRow(
        "SELECT " + kCols +
            " FROM auth_grants g JOIN auth_grant_tokens t ON t.grant_id = g.id WHERE t.token_hash = ? AND t.expires > ?",
        { AccountStore::hashOf(token), now });

    if (!r)
    {
        return std::nullopt;
    }

    const ClientGrant g = read(*r);
    return g.over(now) ? std::nullopt : std::optional(g);
}

std::optional<ClientGrantStore::Shown> ClientGrantStore::byRefresh(const std::string& token) const
{
    std::string family, turn;

    if (!split(token, &family, &turn))
    {
        return std::nullopt;
    }

    const auto r = m_db.queryRow("SELECT " + kCols + ", g.turn_hash FROM auth_grants g WHERE g.family_hash = ?",
                                 { AccountStore::hashOf(family) });

    if (!r)
    {
        return std::nullopt;
    }

    return Shown
    {
        read(*r),
        base::Secret::equal(r->text(12), AccountStore::hashOf(turn))
    };
}

std::optional<ClientGrant> ClientGrantStore::byId(const std::string& id) const
{
    const auto r = m_db.queryRow("SELECT " + kCols + " FROM auth_grants g WHERE g.id = ?", { id });
    return r ? std::optional(read(*r)) : std::nullopt;
}

std::vector<ClientGrant> ClientGrantStore::of(const std::string& account) const
{
    std::vector<ClientGrant> out;

    if (const auto rows = m_db.query(
            "SELECT " + kCols + " FROM auth_grants g WHERE ? = '' OR g.account = ? ORDER BY g.created DESC, g.id",
            { account, account }))
    {
        for (const db::Row& r : *rows)
        {
            out.push_back(read(r));
        }
    }

    return out;
}

void ClientGrantStore::used(const std::string& id, std::int64_t now) const
{
    m_db.execute("UPDATE auth_grants SET last_used = ? WHERE id = ?", { now, id });
}

bool ClientGrantStore::remove(const std::string& id) const
{
    return m_db.execute("DELETE FROM auth_grant_tokens WHERE grant_id = ?", { id }) &&
           m_db.execute("DELETE FROM auth_grants WHERE id = ?", { id });
}

bool ClientGrantStore::removeAll(const std::string& account) const
{
    return m_db.execute(
               "DELETE FROM auth_grant_tokens WHERE grant_id IN (SELECT id FROM auth_grants WHERE account = ?)",
               { account }) &&
           m_db.execute("DELETE FROM auth_grants WHERE account = ?", { account });
}

void ClientGrantStore::dropOver(std::int64_t now) const
{
    m_db.execute("DELETE FROM auth_grants WHERE expires <= ? OR last_used <= ?", { now, now - ClientGrant::kIdle });
    m_db.execute("DELETE FROM auth_grant_tokens WHERE expires <= ? OR grant_id NOT IN (SELECT id FROM auth_grants)",
                 { now });
}

} // namespace updraft::accounts
