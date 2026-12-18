updraft_add_library(state
  SOURCES src/StateDb.cpp src/Migrations.cpp
  PUBLIC_LIBS Updraft::core Qt6::Core Qt6::Sql)
