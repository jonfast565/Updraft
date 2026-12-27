// +--------------------------------------------------------------------------------------------------+
// | File:        Sql.h                                                                               |
// | Description: SQL written once for both engines.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/db/Engine.h"
#include "updraft/db/Export.h"

#include <string>
#include <string_view>

namespace updraft::db
{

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

private:
    static void replaceAll(std::string& s, std::string_view from, std::string_view to);
};

} // namespace updraft::db
