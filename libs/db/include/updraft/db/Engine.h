// +--------------------------------------------------------------------------------------------------+
// | File:        Engine.h                                                                            |
// | Description: The kinds of database that can be used: SQLite or PostgreSQL.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::db
{

enum class Engine
{
    Sqlite,
    Postgres
};

} // namespace updraft::db
