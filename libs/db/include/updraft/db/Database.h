#pragma once
#include "updraft/db/Value.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::db
{

enum class Engine
{
    Sqlite,
    Postgres
};

// SQL written once for both engines. `?` marks a parameter (rewritten to $n for Postgres). Tokens, replaced per
// engine before the statement runs:
//   $ID    integer primary key that numbers itself   (INTEGER PRIMARY KEY | BIGSERIAL PRIMARY KEY)
//   $BLOB  binary column                              (BLOB | BYTEA)
//   $REAL  floating-point column                      (REAL | DOUBLE PRECISION)
// Upserts use `INSERT ... ON CONFLICT(cols) DO UPDATE SET c = excluded.c`, which both engines accept.
class UPDRAFT_DB_EXPORT Sql
{
public:
    static std::string forEngine(std::string_view portable, Engine e);
};

// One connection. Not thread-safe: use one instance per thread. Closing (or destroying) releases the connection.
class UPDRAFT_DB_EXPORT Database
{
public:
    virtual ~Database() = default;
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    // `url`: "sqlite:///abs/path.db", "sqlite::memory:", or a scheme a driver registered ("postgres://..." once
    // db_postgres::PostgresDriver::install() ran). Null with `*err` set on failure.
    static std::unique_ptr<Database> open(const std::string& url, std::string* err);

    // Other engines live in their own libraries, linked only by the programs that need them, and register here.
    using Factory = std::function<std::unique_ptr<Database>(const std::string& url, std::string* err)>;
    static void registerScheme(const std::string& scheme, Factory factory); // scheme without "://", e.g. "postgres"
    static bool supports(const std::string& scheme);

    virtual Engine engine() const = 0;
    virtual bool isOpen() const = 0;
    virtual void close() = 0;

    // Statements without a result set.
    virtual bool execute(std::string_view sql, const Params& params = {}) = 0;
    // A statement with a result set; nullopt on error.
    virtual std::optional<Rows> query(std::string_view sql, const Params& params = {}) = 0;
    // INSERT into a table whose first column is `$ID`; returns the new id.
    virtual std::optional<std::int64_t> insert(std::string_view sql, const Params& params = {}) = 0;
    // Rows changed by the last execute().
    virtual std::int64_t changes() const = 0;

    virtual bool begin() = 0;
    virtual bool commit() = 0;
    virtual bool rollback() = 0;

    const std::string& lastError() const { return m_error; }

    // Helpers on query(): the first row, and the first column of the first row.
    std::optional<Row> queryRow(std::string_view sql, const Params& params = {});
    std::optional<Value> scalar(std::string_view sql, const Params& params = {});

protected:
    Database() = default;
    std::string m_error;
};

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

// Versioned schema: step i holds the statements that take the schema from version i to i+1. Applied in one
// transaction per step; refuses a database newer than the steps.
class UPDRAFT_DB_EXPORT Migrator
{
public:
    using Step = std::vector<std::string>;

    explicit Migrator(std::vector<Step> steps)
        : m_steps(std::move(steps))
    {}

    int latestVersion() const { return static_cast<int>(m_steps.size()); }

    int currentVersion(Database& db) const;
    bool migrate(Database& db, int target, std::string* err) const;

private:
    std::vector<Step> m_steps;
};

} // namespace updraft::db
