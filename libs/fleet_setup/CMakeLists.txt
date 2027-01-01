# A new fleet on this computer: its root, the first account, and a fleet server that runs from now on. Standard C++20 only.
updraft_add_library(fleet_setup
  SOURCES include/updraft/fleet_setup/NewFleet.h src/NewFleet.cpp include/updraft/fleet_setup/ServerService.h include/updraft/fleet_setup/ServerUnit.h src/LaunchdSession.cpp src/OwnSession.cpp src/SystemdSession.cpp src/ServerService.cpp src/ServerUnit.cpp include/updraft/fleet_setup/OwnServer.h src/OwnServer.cpp
  PUBLIC_LIBS Updraft::base Updraft::certs Updraft::keys Updraft::model
  PRIVATE_LIBS Updraft::accounts Updraft::fleet Updraft::io Updraft::tls_openssl)
