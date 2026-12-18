updraft_add_library(uds_persist
  SOURCES src/StateJournalSink.cpp
  PUBLIC_LIBS Updraft::uds_runtime Updraft::state Updraft::core Qt6::Core)
