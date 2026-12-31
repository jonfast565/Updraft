#include "AccountStore.h"

bool AccountStore::createTables() const
{
    return m_db.execute(
        "CREATE TABLE IF NOT EXISTS machine_accounts (machine TEXT PRIMARY KEY, received TEXT NOT NULL, report TEXT NOT NULL)");
}
