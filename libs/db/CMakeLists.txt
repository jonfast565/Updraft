# Std C++20 database layer: one Database interface, SQLite and PostgreSQL drivers. No Qt.
find_package(SQLite3 REQUIRED)

# PostgreSQL is optional: UPDRAFT_WITH_POSTGRES=AUTO (use it when libpq is found), ON (required) or OFF.
set(UPDRAFT_WITH_POSTGRES AUTO CACHE STRING "Build the PostgreSQL driver (AUTO, ON, OFF)")
set(_pg_found FALSE)
if(NOT UPDRAFT_WITH_POSTGRES STREQUAL "OFF")
  list(APPEND CMAKE_PREFIX_PATH /opt/homebrew/opt/libpq /usr/local/opt/libpq)
  if(UPDRAFT_WITH_POSTGRES STREQUAL "ON")
    find_package(PostgreSQL REQUIRED)
  else()
    find_package(PostgreSQL QUIET)
  endif()
  if(PostgreSQL_FOUND)
    set(_pg_found TRUE)
  endif()
endif()

updraft_add_library(db STATIC_TWIN
  SOURCES src/Value.cpp src/Database.cpp src/SqliteDatabase.cpp src/SqliteDatabase.h
          src/PostgresDatabase.cpp src/PostgresDatabase.h
          include/updraft/db/Value.h include/updraft/db/Database.h
  PUBLIC_LIBS $<IF:$<TARGET_EXISTS:SQLite3::SQLite3>,SQLite3::SQLite3,SQLite::SQLite3>)
if(_pg_found)
  target_link_libraries(updraft_db PRIVATE PostgreSQL::PostgreSQL)
  target_compile_definitions(updraft_db PRIVATE UPDRAFT_HAVE_POSTGRES)
  message(STATUS "db: PostgreSQL driver enabled")
else()
  message(STATUS "db: PostgreSQL driver disabled (libpq not found)")
endif()
