# Std C++20 database layer: one Database interface and the SQLite driver. No Qt. Other engines (db_postgres) register
# themselves with Database::registerScheme so programs that do not need them never load them.
find_package(SQLite3 REQUIRED)
updraft_add_library(db STATIC_TWIN
  SOURCES src/Value.cpp src/Database.cpp src/SqliteDatabase.cpp src/SqliteDatabase.h
          include/updraft/db/Value.h include/updraft/db/Database.h
  PUBLIC_LIBS $<IF:$<TARGET_EXISTS:SQLite3::SQLite3>,SQLite3::SQLite3,SQLite::SQLite3>)
