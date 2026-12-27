updraft_add_library(state
  SOURCES src/Rec.cpp src/StateDb.cpp src/Migrations.cpp
  PUBLIC_LIBS Updraft::base Updraft::db)
