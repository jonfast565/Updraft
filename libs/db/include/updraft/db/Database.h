// +--------------------------------------------------------------------------------------------------+
// | File:        Database.h                                                                          |
// | Description: One connection.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/db/Engine.h"
#include "updraft/db/Row.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::db
{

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

} // namespace updraft::db
