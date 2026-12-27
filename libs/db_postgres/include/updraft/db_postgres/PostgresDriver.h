// +--------------------------------------------------------------------------------------------------+
// | File:        PostgresDriver.h                                                                    |
// | Description: PostgreSQL through libpq, in its own library so only the programs that want it (the |
// |              fleet server) load libpq.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/db_postgres/Export.h"

namespace updraft::db
{

// PostgreSQL through libpq, in its own library so only the programs that want it (the fleet server) load libpq.
class UPDRAFT_DB_POSTGRES_EXPORT PostgresDriver
{
public:
    // Makes Database::open accept postgres:// and postgresql:// urls. Call once at startup.
    static void install();
};

} // namespace updraft::db
