# Std C++20 database layer: one Database interface and the SQLite driver. No Qt. Other engines (db_postgres) register
# themselves with Database::registerScheme so programs that do not need them never load them.
find_package(SQLite3 REQUIRED)
updraft_add_library(db STATIC_TWIN
  SOURCES src/Row.cpp src/Database.cpp src/Migrator.cpp src/Sql.cpp src/SqliteDatabase.cpp src/SqliteDatabase.h
          include/updraft/db/Row.h include/updraft/db/Database.h include/updraft/db/Engine.h include/updraft/db/Migrator.h include/updraft/db/Savepoint.h include/updraft/db/Sql.h include/updraft/db/Transaction.h
  PUBLIC_LIBS $<IF:$<TARGET_EXISTS:SQLite3::SQLite3>,SQLite3::SQLite3,SQLite::SQLite3>)
