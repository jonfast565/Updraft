updraft_add_library(client
  SOURCES include/updraft/client/AgentClient.h include/updraft/client/TrayState.h include/updraft/client/TrayText.h src/AgentClient.cpp src/TrayText.cpp
          include/updraft/client/DeskClient.h src/DeskClient.cpp
          include/updraft/client/DeskOffer.h include/updraft/client/DeskTrust.h src/DeskOffer.cpp
          include/updraft/client/RestartClient.h include/updraft/client/RestartPlan.h src/RestartClient.cpp src/RestartPlan.cpp
          include/updraft/client/MessageClient.h include/updraft/client/ReceivedMessage.h src/MessageClient.cpp src/ReceivedMessage.cpp
          include/updraft/client/SettingsClient.h src/SettingsClient.cpp
          include/updraft/client/PortalClient.h src/PortalClient.cpp
  PUBLIC_LIBS Updraft::fleet Updraft::ipc Updraft::io Updraft::base)
