#include "SystemStore.h"

bool SystemStore::createTables() const
{
    return m_db.execute(
        "CREATE TABLE IF NOT EXISTS machine_system (machine TEXT PRIMARY KEY, received TEXT NOT NULL, report TEXT NOT NULL)");
}
