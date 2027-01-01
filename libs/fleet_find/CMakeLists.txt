# Finds fleet servers for a person: the console and updraftctl. Only what the known root vouches for is believed.
# Standard C++20 only.
updraft_add_library(fleet_find
  SOURCES include/updraft/fleet_find/FleetFinder.h src/FleetFinder.cpp src/PapersCall.h src/PapersCall.cpp
  PUBLIC_LIBS Updraft::base Updraft::discover Updraft::discover_net Updraft::keys
  PRIVATE_LIBS Updraft::io Updraft::io_curl Updraft::certs Updraft::model)
