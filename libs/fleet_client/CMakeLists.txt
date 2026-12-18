updraft_add_library(fleet_client
  SOURCES include/updraft/fleet_client/FleetClient.h src/FleetClient.cpp
  PUBLIC_LIBS Qt6::Network Qt6::Core)
