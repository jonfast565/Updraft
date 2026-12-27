// +--------------------------------------------------------------------------------------------------+
// | File:        SqliteDatabase.h                                                                    |
// | Description: A database kept in one SQLite file or in memory.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/db/Database.h"
#include "updraft/db/Engine.h"

struct sqlite3;
struct sqlite3_stmt;

namespace updraft::db
{

class SqliteDatabase final : public Database
{
public:
    SqliteDatabase() = default;

    ~SqliteDatabase() override { close(); }

    // Opens (creating) `path`, or ":memory:". WAL, foreign keys and a busy timeout are set.
    bool open(const std::string& path);

    Engine engine() const override { return Engine::Sqlite; }

    bool isOpen() const override { return m_db != nullptr; }

    void close() override;
    bool execute(std::string_view sql, const Params& params) override;
    std::optional<Rows> query(std::string_view sql, const Params& params) override;
    std::optional<std::int64_t> insert(std::string_view sql, const Params& params) override;

    std::int64_t changes() const override { return m_changes; }

    bool begin() override { return execute("BEGIN", {}); }

    bool commit() override { return execute("COMMIT", {}); }

    bool rollback() override { return execute("ROLLBACK", {}); }

private:
    struct Stmt; // owns one prepared statement
    bool prepare(Stmt& s, std::string_view sql, const Params& params);

    sqlite3* m_db = nullptr;
    std::int64_t m_changes = 0;
};

} // namespace updraft::db
