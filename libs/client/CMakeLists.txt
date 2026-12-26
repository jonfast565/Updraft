updraft_add_library(client
  SOURCES include/updraft/client/AgentClient.h src/AgentClient.cpp
          include/updraft/client/DeskClient.h src/DeskClient.cpp
          include/updraft/client/DeskTrust.h src/DeskTrust.cpp
          include/updraft/client/RestartClient.h src/RestartClient.cpp
          include/updraft/client/MessageClient.h src/MessageClient.cpp
          include/updraft/client/SettingsClient.h src/SettingsClient.cpp
          include/updraft/client/PortalClient.h src/PortalClient.cpp
  PUBLIC_LIBS Updraft::fleet Updraft::ipc Updraft::io Updraft::base)
