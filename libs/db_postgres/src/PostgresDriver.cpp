#include "updraft/db_postgres/PostgresDriver.h"

#include "PostgresDatabase.h"

#include <libpq-fe.h>
#include <cstdlib>
#include <cstring>

namespace updraft::db
{

void PostgresDriver::install()
{
    const auto open = [](const std::string& url, std::string* err) -> std::unique_ptr<Database>
    {
        auto db = std::make_unique<PostgresDatabase>();

        if (db->open(url))
        {
            return db;
        }

        if (err)
        {
            *err = db->lastError();
        }

        return nullptr;
    };

    Database::registerScheme("postgres", open);
    Database::registerScheme("postgresql", open);
}

} // namespace updraft::db
