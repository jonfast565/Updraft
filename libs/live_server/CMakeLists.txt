# The live channel's server: keeps the lines of agents and consoles open and tells each what has news. It runs in
# updraft-fleet-server. Standard C++20.
updraft_add_library(live_server
  SOURCES include/updraft/live_server/Hub.h src/Hub.cpp src/HubLine.cpp
  PUBLIC_LIBS Updraft::live Updraft::httpserver)
