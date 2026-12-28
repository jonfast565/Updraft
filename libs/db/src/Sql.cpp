#include "updraft/db/Sql.h"

#include "updraft/db/Engine.h"

namespace updraft::db
{

void Sql::replaceAll(std::string& s, std::string_view from, std::string_view to)
{
    for (std::size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size()))
    {
        s.replace(at, from.size(), to);
    }
}

std::string Sql::forEngine(std::string_view portable, Engine e)
{
    std::string text(portable);
    const bool pg = e == Engine::Postgres;

    replaceAll(text, "$ID", pg ? "BIGSERIAL PRIMARY KEY" : "INTEGER PRIMARY KEY");
    replaceAll(text, "$BLOB", pg ? "BYTEA" : "BLOB");
    replaceAll(text, "$REAL", pg ? "DOUBLE PRECISION" : "REAL");
    return text;
}

} // namespace updraft::db
