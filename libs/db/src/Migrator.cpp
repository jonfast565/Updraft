#include "updraft/db/Migrator.h"

#include "updraft/db/Database.h"
#include "updraft/db/Transaction.h"

namespace updraft::db
{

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
