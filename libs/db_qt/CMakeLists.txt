# Header-only Qt conversions for libs/db (QtDb.h), for code that still holds QString; not part of libs/db itself.
add_library(updraft_db_qt INTERFACE)
add_library(Updraft::db_qt ALIAS updraft_db_qt)
target_include_directories(updraft_db_qt INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(updraft_db_qt INTERFACE Updraft::db Qt6::Core)
