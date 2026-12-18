updraft_add_library(state
  SOURCES src/StateDb.cpp src/Migrations.cpp
  PUBLIC_LIBS Updraft::core Updraft::db Updraft::db_qt Qt6::Core)
