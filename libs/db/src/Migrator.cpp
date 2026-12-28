#include "updraft/db/Migrator.h"

#include "updraft/db/Database.h"
#include "updraft/db/Transaction.h"

namespace updraft::db
{

int Migrator::currentVersion(Database& db) const
{
    const auto scalar = db.scalar("SELECT version FROM schema_version");

    if (!scalar)
    {
        return 0;
    }

    const auto* number = std::get_if<std::int64_t>(&*scalar);

    return number ? static_cast<int>(*number) : 0;
}

bool Migrator::fail(std::string* err, const std::string& why)
{
    if (err)
    {
        *err = why;
    }

    return false;
}

bool Migrator::migrate(Database& db, int target, std::string* err) const
{
    if (!db.execute("CREATE TABLE IF NOT EXISTS schema_version (version INTEGER NOT NULL)"))
    {
        return fail(err, db.lastError());
    }

    int current = currentVersion(db);

    if (current > latestVersion())
    {
        return fail(err, "database schema v" + std::to_string(current) + " is newer than this build (v" +
                             std::to_string(latestVersion()) + ")");
    }

    for (; current < target; ++current)
    {
        if (!stepFrom(db, current, err))
        {
            return false;
        }
    }

    return true;
}

bool Migrator::stepFrom(Database& db, int version, std::string* err) const
{
    Transaction tx(db);

    if (!tx.started())
    {
        return fail(err, db.lastError());
    }

    for (const std::string& statement : m_steps[static_cast<std::size_t>(version)])
    {
        if (!db.execute(statement))
        {
            return fail(err, db.lastError() + " [" + statement.substr(0, 80) + "]");
        }
    }

    const bool ok = version == 0 ? db.execute("INSERT INTO schema_version(version) VALUES (1)")
                                 : db.execute("UPDATE schema_version SET version = ?", { std::int64_t(version + 1) });
    if (!ok || !tx.commit())
    {
        return fail(err, db.lastError());
    }

    return true;
}

} // namespace updraft::db
