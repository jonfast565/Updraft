updraft_add_library(state
  SOURCES src/StateDb.cpp src/Migrations.cpp
  PUBLIC_LIBS Updraft::core Updraft::db Qt6::Core)
