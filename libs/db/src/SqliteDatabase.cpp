#include "SqliteDatabase.h"

#include <sqlite3.h>

#include <filesystem>
#include "updraft/db/Sql.h"

namespace updraft::db
{

// RAII for sqlite3_stmt: finalized on every path.
struct SqliteDatabase::Stmt
{
    sqlite3_stmt* s = nullptr;
    Stmt() = default;
    Stmt(const Stmt&) = delete;
    Stmt& operator=(const Stmt&) = delete;

    ~Stmt() { sqlite3_finalize(s); }
};

bool SqliteDatabase::open(const std::string& path)
{
    close();

    if (path != ":memory:")
    {
        std::error_code ec;
        const auto parent = std::filesystem::absolute(path, ec).parent_path();
        if (!ec)
        {
            std::filesystem::create_directories(parent, ec);
        }
    }

    if (sqlite3_open_v2(path.c_str(), &m_db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
                        nullptr) != SQLITE_OK)
    {
        m_error = m_db ? sqlite3_errmsg(m_db) : "out of memory";
        close();
        return false;
    }

    sqlite3_busy_timeout(m_db, 5000);

    for (const char* pragma : { "PRAGMA journal_mode=WAL", "PRAGMA foreign_keys=ON", "PRAGMA synchronous=NORMAL" })
    {
        if (!query(pragma, {}))
        {
            close();
            return false;
        } // journal_mode returns a row
    }

    return true;
}

void SqliteDatabase::close()
{
    if (m_db)
    {
        sqlite3_close_v2(m_db);
    }

    m_db = nullptr;
}

bool SqliteDatabase::prepare(Stmt& st, std::string_view sql, const Params& params)
{
    if (!m_db)
    {
        m_error = "database is closed";
        return false;
    }

    const std::string text = Sql::forEngine(sql, Engine::Sqlite);
    if (sqlite3_prepare_v2(m_db, text.data(), static_cast<int>(text.size()), &st.s, nullptr) != SQLITE_OK)
    {
        m_error = sqlite3_errmsg(m_db);
        return false;
    }

    if (sqlite3_bind_parameter_count(st.s) != static_cast<int>(params.size()))
    {
        m_error = "wrong number of parameters";
        return false;
    }

    int i = 1;
    for (const Value& v : params)
    {
        int rc = SQLITE_OK;

        if (const auto* number = std::get_if<std::int64_t>(&v))
        {
            rc = sqlite3_bind_int64(st.s, i, *number);
        }
        else if (const auto* number = std::get_if<double>(&v))
        {
            rc = sqlite3_bind_double(st.s, i, *number);
        }
        else if (const auto* otherText = std::get_if<std::string>(&v))
        {
            rc = sqlite3_bind_text64(st.s, i, otherText->data(), otherText->size(), SQLITE_TRANSIENT, SQLITE_UTF8);
        }
        else if (const auto* blob = std::get_if<Blob>(&v))
        {
            rc = sqlite3_bind_blob64(st.s, i, blob->data(), blob->size(), SQLITE_TRANSIENT);
        }
        else
        {
            rc = sqlite3_bind_null(st.s, i);
        }

        if (rc != SQLITE_OK)
        {
            m_error = sqlite3_errmsg(m_db);
            return false;
        }

        ++i;
    }

    return true;
}

static Value column(sqlite3_stmt* s, int i)
{
    switch (sqlite3_column_type(s, i))
    {
    case SQLITE_INTEGER:
        return std::int64_t(sqlite3_column_int64(s, i));
    case SQLITE_FLOAT:
        return sqlite3_column_double(s, i);
    case SQLITE_TEXT:
        return std::string(reinterpret_cast<const char*>(sqlite3_column_text(s, i)),
                           std::size_t(sqlite3_column_bytes(s, i)));
    case SQLITE_BLOB:
    {
        const auto* p = static_cast<const std::uint8_t*>(sqlite3_column_blob(s, i));

        return Blob(p, p + sqlite3_column_bytes(s, i));
    }
    default:
        return std::monostate{};
    }
}

std::optional<Rows> SqliteDatabase::query(std::string_view sql, const Params& params)
{
    Stmt st;

    if (!prepare(st, sql, params))
    {
        return std::nullopt;
    }

    const int n = sqlite3_column_count(st.s);
    auto names = std::make_shared<std::vector<std::string>>();

    for (int i = 0; i < n; ++i)
    {
        names->push_back(sqlite3_column_name(st.s, i));
    }

    Rows rows;
    int rc;

    while ((rc = sqlite3_step(st.s)) == SQLITE_ROW)
    {
        std::vector<Value> values;

        for (int i = 0; i < n; ++i)
        {
            values.push_back(column(st.s, i));
        }

        rows.emplace_back(names, std::move(values));
    }

    if (rc != SQLITE_DONE)
    {
        m_error = sqlite3_errmsg(m_db);
        return std::nullopt;
    }

    m_changes = sqlite3_changes(m_db);
    return rows;
}

bool SqliteDatabase::execute(std::string_view sql, const Params& params)
{
    return query(sql, params).has_value();
}

std::optional<std::int64_t> SqliteDatabase::insert(std::string_view sql, const Params& params)
{
    if (!execute(sql, params))
    {
        return std::nullopt;
    }

    return std::int64_t(sqlite3_last_insert_rowid(m_db));
}

} // namespace updraft::db
