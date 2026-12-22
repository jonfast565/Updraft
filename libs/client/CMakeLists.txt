updraft_add_library(client
  SOURCES include/updraft/client/AgentClient.h src/AgentClient.cpp
          include/updraft/client/DeskClient.h src/DeskClient.cpp
          include/updraft/client/DeskTrust.h src/DeskTrust.cpp
  PUBLIC_LIBS Updraft::fleet Updraft::ipc Updraft::io Updraft::base)
