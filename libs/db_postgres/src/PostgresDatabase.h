// +--------------------------------------------------------------------------------------------------+
// | File:        PostgresDatabase.h                                                                  |
// | Description: PostgreSQL through libpq; compiled in only when libpq was found at configure time   |
// |              (UPDRAFT_HAVE_POSTGRES).                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/db/Database.h"
#include "updraft/db/Engine.h"

struct pg_conn;

namespace updraft::db
{

// PostgreSQL through libpq; compiled in only when libpq was found at configure time (UPDRAFT_HAVE_POSTGRES).
class PostgresDatabase final : public Database
{
public:
    PostgresDatabase() = default;

    ~PostgresDatabase() override { close(); }

    bool open(const std::string& url);

    Engine engine() const override { return Engine::Postgres; }

    bool isOpen() const override { return m_conn != nullptr; }

    void close() override;

    bool execute(std::string_view sql, const Params& params) override { return run(sql, params).has_value(); }

    std::optional<Rows> query(std::string_view sql, const Params& params) override { return run(sql, params); }

    std::optional<std::int64_t> insert(std::string_view sql, const Params& params) override;

    std::int64_t changes() const override { return m_changes; }

    bool begin() override { return execute("BEGIN", {}); }

    bool commit() override { return execute("COMMIT", {}); }

    bool rollback() override { return execute("ROLLBACK", {}); }

    // `?` placeholders to $1, $2, ... (quoted text is left alone).
    static std::string numberPlaceholders(std::string_view sql);

private:
    std::optional<Rows> run(std::string_view sql, const Params& params);

    pg_conn* m_conn = nullptr;
    std::int64_t m_changes = 0;
};

} // namespace updraft::db
