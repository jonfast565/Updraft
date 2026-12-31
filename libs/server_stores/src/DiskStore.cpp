#include "DiskStore.h"

bool DiskStore::createTables() const
{
    return m_db.execute(
        "CREATE TABLE IF NOT EXISTS machine_disks (machine TEXT PRIMARY KEY, received TEXT NOT NULL, report TEXT NOT NULL)");
}
