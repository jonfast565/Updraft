#include "PostgresDatabase.h"

#include "Result.h"
#include "updraft/db/Sql.h"
#include "updraft/db_postgres/PostgresDriver.h"

#include <libpq-fe.h>
#include <cstdlib>
#include <cstring>

namespace updraft::db
{

std::string PostgresDatabase::numberPlaceholders(std::string_view sql)
{
    std::string out;

    int n = 0;
    bool quoted = false;
    for (const char c : sql)
    {
        if (c == '\'')
        {
            quoted = !quoted;
        }

        if (c == '?' && !quoted)
        {
            out += '$' + std::to_string(++n);
        }
        else
        {
            out += c;
        }
    }

    return out;
}

namespace
{

std::string toHex(const Blob& b)
{
    static const char* d = "0123456789abcdef";
    std::string text = "\\x";

    for (const std::uint8_t c : b)
    {
        text += d[c >> 4];
        text += d[c & 15];
    }

    return text;
}

Blob fromHex(const char* s)
{
    Blob blob;

    if (s[0] != '\\' || s[1] != 'x')
    {
        return blob;
    }

    for (const char* p = s + 2; p[0] && p[1]; p += 2)
    {
        const char pair[3] = { p[0], p[1], 0 };

        blob.push_back(static_cast<std::uint8_t>(std::strtoul(pair, nullptr, 16)));
    }

    return blob;
}

Value cell(PGresult* r, int row, int col)
{
    if (PQgetisnull(r, row, col))
    {
        return std::monostate{};
    }

    const char* v = PQgetvalue(r, row, col);
    switch (PQftype(r, col))
    {
    case 16:
        return std::int64_t(v[0] == 't'); // bool
    case 20:
    case 21:
    case 23:
        return std::int64_t(std::strtoll(v, nullptr, 10)); // int8/int2/int4
    case 700:
    case 701:
    case 1700:
        return std::strtod(v, nullptr); // float4/float8/numeric
    case 17:
        return fromHex(v); // bytea
    default:
        return std::string(v);
    }
}

}

bool PostgresDatabase::open(const std::string& url)
{
    close();
    m_conn = PQconnectdb(url.c_str());

    if (!m_conn || PQstatus(m_conn) != CONNECTION_OK)
    {
        m_error = m_conn ? PQerrorMessage(m_conn) : "out of memory";
        close();
        return false;
    }

    return true;
}

void PostgresDatabase::close()
{
    if (m_conn)
    {
        PQfinish(m_conn);
    }

    m_conn = nullptr;
}

std::optional<Rows> PostgresDatabase::run(std::string_view sql, const Params& params)
{
    if (!m_conn)
    {
        m_error = "database is closed";
        return std::nullopt;
    }

    const std::string text = numberPlaceholders(Sql::forEngine(sql, Engine::Postgres));
    std::vector<std::string> store(params.size()); // keeps the text of each parameter alive for the call
    std::vector<const char*> values(params.size(), nullptr);

    for (std::size_t i = 0; i < params.size(); ++i)
    {
        const Value& value = params[i];
        if (const auto* number = std::get_if<std::int64_t>(&value))
        {
            store[i] = std::to_string(*number);
        }
        else if (const auto* number = std::get_if<double>(&value))
        {
            store[i] = std::to_string(*number);
        }
        else if (const auto* otherText = std::get_if<std::string>(&value))
        {
            store[i] = *otherText;
        }
        else if (const auto* blob = std::get_if<Blob>(&value))
        {
            store[i] = toHex(*blob);
        }
        else
        {
            continue;
        }

        values[i] = store[i].c_str();
    }

    Result res(PQexecParams(m_conn, text.c_str(), static_cast<int>(params.size()), nullptr, values.data(), nullptr,
                            nullptr, 0));

    const ExecStatusType st = PQresultStatus(res.r);
    if (st != PGRES_COMMAND_OK && st != PGRES_TUPLES_OK)
    {
        m_error = PQerrorMessage(m_conn);
        return std::nullopt;
    }

    m_changes = std::strtoll(PQcmdTuples(res.r), nullptr, 10);

    auto names = std::make_shared<std::vector<std::string>>();

    for (int c = 0; c < PQnfields(res.r); ++c)
    {
        names->push_back(PQfname(res.r, c));
    }

    Rows rows;

    for (int r = 0; r < PQntuples(res.r); ++r)
    {
        std::vector<Value> row;

        for (int c = 0; c < PQnfields(res.r); ++c)
        {
            row.push_back(cell(res.r, r, c));
        }

        rows.emplace_back(names, std::move(row));
    }

    return rows;
}

std::optional<std::int64_t> PostgresDatabase::insert(std::string_view sql, const Params& params)
{
    auto rows = run(std::string(sql) + " RETURNING id", params);

    if (!rows || rows->empty())
    {
        return std::nullopt;
    }

    return rows->front().integer(0);
}

} // namespace updraft::db
