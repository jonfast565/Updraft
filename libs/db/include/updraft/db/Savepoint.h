// +--------------------------------------------------------------------------------------------------+
// | File:        Savepoint.h                                                                         |
// | Description: A nested unit inside a Transaction: a failed statement after it can be undone       |
// |              without losing the rest of the transaction (PostgreSQL otherwise aborts the whole   |
// |              transaction on the first error).                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/db/Database.h"

namespace updraft::db
{

// A nested unit inside a Transaction: a failed statement after it can be undone without losing the rest of the
// transaction (PostgreSQL otherwise aborts the whole transaction on the first error). Released on release(), rolled
// back to when it goes out of scope unreleased.
class UPDRAFT_DB_EXPORT Savepoint
{
public:
    explicit Savepoint(Database& db)
        : m_db(db),
          m_open(db.execute("SAVEPOINT updraft_sp"))
    {}

    ~Savepoint()
    {
        if (!m_open)
        {
            return;
        }

        m_db.execute("ROLLBACK TO SAVEPOINT updraft_sp");
        m_db.execute("RELEASE SAVEPOINT updraft_sp");
    }

    Savepoint(const Savepoint&) = delete;
    Savepoint& operator=(const Savepoint&) = delete;

    bool release()
    {
        if (!m_open)
        {
            return false;
        }

        m_open = false;
        return m_db.execute("RELEASE SAVEPOINT updraft_sp");
    }

private:
    Database& m_db;
    bool m_open;
};

} // namespace updraft::db
