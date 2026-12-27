#include "updraft/db/Database.h"
#include "SqliteDatabase.h"
#include <map>
#include <mutex>

namespace updraft::db
{

namespace
{

void replaceAll(std::string& s, std::string_view from, std::string_view to)
{
    for (std::size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size()))
    {
        s.replace(at, from.size(), to);
    }
}

} // namespace

std::string Sql::forEngine(std::string_view portable, Engine e)
{
    std::string s(portable);
    const bool pg = e == Engine::Postgres;
    replaceAll(s, "$ID", pg ? "BIGSERIAL PRIMARY KEY" : "INTEGER PRIMARY KEY");
    replaceAll(s, "$BLOB", pg ? "BYTEA" : "BLOB");
    replaceAll(s, "$REAL", pg ? "DOUBLE PRECISION" : "REAL");
    return s;
}

namespace
{

class Registry
{
public:
    static Registry& instance()
    {
        static Registry r;
        return r;
    }

    void add(const std::string& scheme, Database::Factory f)
    {
        std::lock_guard l(m_lock);
        m_factories[scheme] = std::move(f);
    }

    Database::Factory find(const std::string& scheme)
    {
        std::lock_guard l(m_lock);
        const auto it = m_factories.find(scheme);
        return it == m_factories.end() ? nullptr : it->second;
    }

private:
    std::mutex m_lock;
    std::map<std::string, Database::Factory> m_factories;
};

} // namespace

void Database::registerScheme(const std::string& scheme, Factory factory)
{
    Registry::instance().add(scheme, std::move(factory));
}

bool Database::supports(const std::string& scheme)
{
    return scheme == "sqlite" || Registry::instance().find(scheme) != nullptr;
}

std::unique_ptr<Database> Database::open(const std::string& url, std::string* err)
{
    auto fail = [&](std::string why) -> std::unique_ptr<Database>
    {
        if (err)
        {
            *err = std::move(why);
        }

        return nullptr;
    };

    if (url.rfind("sqlite:", 0) == 0)
    {
        std::string path = url.substr(7);

        if (path.rfind("//", 0) == 0)
        {
            path = path.substr(2); // sqlite:///abs -> /abs
        }

        if (path.empty())
        {
            return fail("empty sqlite path");
        }

        auto db = std::make_unique<SqliteDatabase>();

        if (!db->open(path))
        {
            return fail(db->lastError());
        }

        return db;
    }

    const auto colon = url.find("://");

    if (colon == std::string::npos)
    {
        return fail("not a database url");
    }

    if (const Factory f = Registry::instance().find(url.substr(0, colon)))
    {
        return f(url, err);
    }

    return fail("no driver for " + url.substr(0, colon) + ":// in this program");
}

std::optional<Row> Database::queryRow(std::string_view sql, const Params& params)
{
    auto rows = query(sql, params);

    if (!rows || rows->empty())
    {
        return std::nullopt;
    }

    return std::move(rows->front());
}

std::optional<Value> Database::scalar(std::string_view sql, const Params& params)
{
    auto row = queryRow(sql, params);

    if (!row || row->size() == 0)
    {
        return std::nullopt;
    }

    return row->value(0);
}

int Migrator::currentVersion(Database& db) const
{
    const auto v = db.scalar("SELECT version FROM schema_version");

    if (!v)
    {
        return 0;
    }

    const auto* n = std::get_if<std::int64_t>(&*v);
    return n ? static_cast<int>(*n) : 0;
}

bool Migrator::migrate(Database& db, int target, std::string* err) const
{
    auto fail = [&](const std::string& why)
    {
        if (err)
        {
            *err = why;
        }

        return false;
    };

    if (!db.execute("CREATE TABLE IF NOT EXISTS schema_version (version INTEGER NOT NULL)"))
    {
        return fail(db.lastError());
    }

    int current = currentVersion(db);

    if (current > latestVersion())
    {
        return fail("database schema v" + std::to_string(current) + " is newer than this build (v" +
                    std::to_string(latestVersion()) + ")");
    }

    for (; current < target; ++current)
    {
        Transaction tx(db);

        if (!tx.started())
        {
            return fail(db.lastError());
        }

        for (const std::string& stmt : m_steps[static_cast<std::size_t>(current)])
        {
            if (!db.execute(stmt))
            {
                return fail(db.lastError() + " [" + stmt.substr(0, 80) + "]");
            }
        }

        const bool ok = current == 0
                            ? db.execute("INSERT INTO schema_version(version) VALUES (1)")
                            : db.execute("UPDATE schema_version SET version = ?", { std::int64_t(current + 1) });
        if (!ok || !tx.commit())
        {
            return fail(db.lastError());
        }
    }

    return true;
}

} // namespace updraft::db
