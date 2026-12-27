// +--------------------------------------------------------------------------------------------------+
// | File:        Transaction.h                                                                       |
// | Description: Commits on commit(); rolls back when it goes out of scope uncommitted.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/db/Database.h"

namespace updraft::db
{

// Commits on commit(); rolls back when it goes out of scope uncommitted.
class UPDRAFT_DB_EXPORT Transaction
{
public:
    explicit Transaction(Database& db)
        : m_db(db),
          m_open(db.begin())
    {}

    ~Transaction()
    {
        if (m_open)
        {
            m_db.rollback();
        }
    }

    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;

    bool started() const { return m_open; }

    bool commit()
    {
        if (!m_open)
        {
            return false;
        }

        m_open = false;
        return m_db.commit();
    }

private:
    Database& m_db;
    bool m_open;
};

} // namespace updraft::db
