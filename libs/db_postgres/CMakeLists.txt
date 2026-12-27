# PostgreSQL driver for libs/db (libpq). Linked only by the fleet server and tests; UPDRAFT_WITH_POSTGRES=AUTO|ON|OFF.
set(UPDRAFT_WITH_POSTGRES AUTO CACHE STRING "Build the PostgreSQL driver (AUTO, ON, OFF)")
if(UPDRAFT_WITH_POSTGRES STREQUAL "OFF")
  return()
endif()
list(APPEND CMAKE_PREFIX_PATH /opt/homebrew/opt/libpq /usr/local/opt/libpq)
if(UPDRAFT_WITH_POSTGRES STREQUAL "ON")
  find_package(PostgreSQL REQUIRED)
else()
  find_package(PostgreSQL QUIET)
endif()
if(NOT PostgreSQL_FOUND)
  message(STATUS "db_postgres: libpq not found, PostgreSQL support is not built")
  return()
endif()
updraft_add_library(db_postgres
  SOURCES src/PostgresDatabase.cpp src/PostgresDriver.cpp src/PostgresDatabase.h include/updraft/db_postgres/PostgresDriver.h
  PUBLIC_LIBS Updraft::db
  PRIVATE_LIBS PostgreSQL::PostgreSQL)
target_include_directories(updraft_db_postgres PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../db/src)
