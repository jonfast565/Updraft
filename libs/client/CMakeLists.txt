updraft_add_library(client
  SOURCES include/updraft/client/AgentClient.h src/AgentClient.cpp
  PUBLIC_LIBS Updraft::ipc Updraft::io Updraft::base)
